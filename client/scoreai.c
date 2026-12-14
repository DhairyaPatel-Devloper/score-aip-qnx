/*
 * scoreai.c - client library of the score-aip service (transport independent)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Surviving a service restart. Every session remembers the load request
 * that made it. When a call finds the service gone (QNX: ESRCH or EBADF from
 * the dead server's channel; Linux: a closed socket), it returns
 * SCOREAI_EUNAVAIL at once, so a periodic safety loop never blocks on it.
 * The next call reopens the service and replays the loads; the handles the
 * application holds stay valid and now point at sessions on the new service
 * (models load again from its verified store). No call waits or retries on
 * its own: what to do while the service is away is the application's
 * decision, which for a safety function means its fail-safe.
 */
#include "scoreai.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "aip_proto.h"
#include "aipc.h"

#include <signal.h>
_Static_assert(sizeof(struct sigevent) <= AIP_EVENT_BYTES, "struct sigevent must fit the wire field");
#define AIP_EVENT_SIZE sizeof(struct sigevent)

typedef struct {
    scoreai_session_t handle;      /* what the application holds */
    uint32_t          sid;         /* session id on the current service */
    int               alive;       /* 0 if it could not be restored */
    aip_msg_load_t    load;        /* the request that made it, replayed after a restart */
} csess_t;

typedef struct retired {
    aipc_t         *t;
    struct retired *next;
} retired_t;

typedef struct {
    uint32_t ticket;
    uint8_t  event[AIP_EVENT_BYTES];   /* the registered event, released at collect */
} pend_t;

struct scoreai_conn {
    pthread_mutex_t lk;            /* guards everything below; never held across a call */
    aipc_t   *t;
    int32_t   server_pid;
    char      server_version[16];  /* from the handshake */
    char      pkg_detail[112];     /* detail of the last package operation */
    char      path[AIP_PATH_MAX];
    int       has_path;
    int       broken;              /* the service went away: reopen on the next call */
    uint32_t  reconnects;
    uint32_t  next_handle;
    csess_t  *sess;
    size_t    nsess, capsess;
    retired_t *retired;            /* old transports, freed at close (a thread may still be in one) */
    pend_t   *pend;                /* async requests not collected yet */
    size_t    npend, cappend;
};

static void put(char *dst, size_t cap, const char *src)
{
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Transport errors that mean the service is gone (it died or is restarting). */
static int gone(int e)
{
    switch (e) {
    case EPIPE: case ECONNRESET: case ENOTCONN: case ECONNREFUSED:
    case ENOENT: case ESRCH: case EBADF:
        return 1;
    default:
        return 0;
    }
}

static int map_err(scoreai_t c, aipc_t *t, int rc)
{
    if (!rc) return SCOREAI_EOK;
    if (gone(rc)) {
        pthread_mutex_lock(&c->lk);
        if (c->t == t) c->broken = 1;              /* not if another thread already reconnected */
        pthread_mutex_unlock(&c->lk);
        return SCOREAI_EUNAVAIL;
    }
    if (rc == EPERM || rc == EACCES) return SCOREAI_EDENIED;
    if (rc == ENOSYS) return SCOREAI_ENOSYS;
    return SCOREAI_EINTERNAL;
}

/* One request on the current transport, no reconnect. Called with lk held
 * only from reconnect_locked(). */
static int raw_locked(scoreai_t c, int cmd, void *msg, size_t len)
{
    int rc = aipc_call(c->t, cmd, msg, len, len, 0, -1);
    if (rc && gone(rc)) { c->broken = 1; return SCOREAI_EUNAVAIL; }
    if (rc == EPERM || rc == EACCES) return SCOREAI_EDENIED;
    if (rc == ENOSYS) return SCOREAI_ENOSYS;
    return rc ? SCOREAI_EINTERNAL : SCOREAI_EOK;
}

/* The handshake, on a transport nobody else uses yet: both sides check that
 * they speak the same protocol. A service older than v0.3 does not know the
 * command at all, which is the same answer. */
static int hello(aipc_t *t, int32_t *pid, char *ver, size_t vlen)
{
    aip_msg_hello_t h;
    memset(&h, 0, sizeof(h));
    h.client_proto = AIP_PROTO_VERSION;
    put(h.client_version, sizeof(h.client_version), SCOREAI_VERSION_STRING);
    int rc = aipc_call(t, AIP_C_HELLO, &h, sizeof(h), sizeof(h), 0, -1);
    if (rc) {
        if (gone(rc)) return SCOREAI_EUNAVAIL;
        if (rc == EPERM || rc == EACCES) return SCOREAI_EDENIED;
        return SCOREAI_EVERSION;                    /* unknown command: an older service */
    }
    char sv[sizeof(h.server_version) + 1];
    memcpy(sv, h.server_version, sizeof(h.server_version));
    sv[sizeof(h.server_version)] = '\0';
    put(ver, vlen, sv);
    if (h.result == SCOREAI_EVERSION || h.server_proto != AIP_PROTO_VERSION) return SCOREAI_EVERSION;
    if (h.result) return h.result;
    *pid = h.server_pid;
    return SCOREAI_EOK;
}

/* Reopen the service and restore every session. Fails fast (EUNAVAIL)
 * while the service is not back yet, and with EVERSION if what came back
 * speaks another protocol (an update that does not match this client). */
static int reconnect_locked(scoreai_t c)
{
    int err = 0;
    aipc_t *t = aipc_open(c->has_path ? c->path : NULL, &err);
    if (!t) return SCOREAI_EUNAVAIL;
    int32_t pid = 0;
    int hr = hello(t, &pid, c->server_version, sizeof(c->server_version));
    if (hr) { aipc_close(t); return hr; }
    retired_t *r = malloc(sizeof(*r));
    if (!r) { aipc_close(t); return SCOREAI_EINTERNAL; }
    r->t = c->t;
    r->next = c->retired;
    c->retired = r;
    c->t = t;
    c->broken = 0;
    c->server_pid = pid;
    for (size_t i = 0; i < c->nsess && !c->broken; i++) {
        aip_msg_load_t m = c->sess[i].load;
        int rc = raw_locked(c, AIP_C_LOAD, &m, sizeof(m));
        c->sess[i].alive = rc == SCOREAI_EOK && m.result == SCOREAI_EOK;
        if (c->sess[i].alive) c->sess[i].sid = m.session_id;
    }
    if (c->broken) return SCOREAI_EUNAVAIL;      /* gone again while restoring */
    c->reconnects++;
    return SCOREAI_EOK;
}

/* The transport to use for the next request, after reconnecting if needed. */
static int take(scoreai_t c, aipc_t **t)
{
    pthread_mutex_lock(&c->lk);
    int rc = c->broken ? reconnect_locked(c) : SCOREAI_EOK;
    *t = c->t;
    pthread_mutex_unlock(&c->lk);
    return rc;
}

static int call(scoreai_t c, int cmd, void *msg, size_t len)
{
    aipc_t *t;
    int rc = take(c, &t);
    if (rc) return rc;
    return map_err(c, t, aipc_call(t, cmd, msg, len, len, 0, -1));
}

static csess_t *find_locked(scoreai_t c, scoreai_session_t h)
{
    for (size_t i = 0; i < c->nsess; i++)
        if (c->sess[i].handle == h) return &c->sess[i];
    return NULL;
}

/* The service's id for a session handle, or 0 if it has none (unknown, or
 * not restored after a restart). */
static uint32_t sid_of(scoreai_t c, scoreai_session_t h)
{
    pthread_mutex_lock(&c->lk);
    csess_t *s = find_locked(c, h);
    uint32_t sid = s && s->alive ? s->sid : 0;
    pthread_mutex_unlock(&c->lk);
    return sid;
}

int scoreai_open(scoreai_t *conn, const char *path)
{
    if (!conn) return SCOREAI_EINVAL;
    *conn = NULL;
    struct scoreai_conn *c = calloc(1, sizeof(*c));
    if (!c) return SCOREAI_EINTERNAL;
    int err = 0;
    c->t = aipc_open(path, &err);
    if (!c->t) {
        free(c);
        if (err == EACCES || err == EPERM) return SCOREAI_EDENIED;
        return gone(err) ? SCOREAI_EUNAVAIL : SCOREAI_EINTERNAL;
    }
    int hr = hello(c->t, &c->server_pid, c->server_version, sizeof(c->server_version));
    if (hr) {
        aipc_close(c->t);
        free(c);
        return hr;
    }
    pthread_mutex_init(&c->lk, NULL);
    if (path) {
        put(c->path, sizeof(c->path), path);
        c->has_path = 1;
    }
    *conn = c;
    return SCOREAI_EOK;
}

const char *scoreai_version(void)
{
    return SCOREAI_VERSION_STRING;
}

const char *scoreai_server_version(scoreai_t c)
{
    return c ? c->server_version : "";
}

void scoreai_close(scoreai_t c)
{
    if (!c) return;
    aipc_close(c->t);
    for (retired_t *r = c->retired, *n; r; r = n) {
        n = r->next;
        aipc_close(r->t);
        free(r);
    }
    for (size_t i = 0; i < c->npend; i++) aipc_event_unregister(c->t, c->pend[i].event);
    free(c->pend);
    free(c->sess);
    pthread_mutex_destroy(&c->lk);
    free(c);
}

uint32_t scoreai_reconnects(scoreai_t c)
{
    if (!c) return 0;
    pthread_mutex_lock(&c->lk);
    uint32_t n = c->reconnects;
    pthread_mutex_unlock(&c->lk);
    return n;
}

int scoreai_status(scoreai_t c, scoreai_status_t *out)
{
    if (!c || !out) return SCOREAI_EINVAL;
    aip_msg_status_t st;
    memset(&st, 0, sizeof(st));
    int rc = call(c, AIP_C_STATUS, &st, sizeof(st));
    if (rc) return rc;
    memset(out, 0, sizeof(*out));
    out->proto_version = st.proto_version;
    out->server_pid = st.server_pid;
    out->models_loaded = st.models_loaded;
    out->sessions = st.sessions;
    out->connections = st.connections;
    out->qm_queue_depth = st.qm_queue_depth;
    out->qm_workers = st.qm_workers;
    out->dev_mode = st.dev_mode;
    out->uptime_ns = st.uptime_ns;
    out->invokes = st.invokes;
    out->ok = st.ok;
    out->timeouts = st.timeouts;
    out->partials = st.partials;
    out->cancels = st.cancels;
    out->denials = st.denials;
    out->errors = st.errors;
    put(out->os, sizeof(out->os), st.os);
    put(out->backends, sizeof(out->backends), st.backends);
    put(out->qm_sched, sizeof(out->qm_sched), st.qm_sched);
    put(out->access, sizeof(out->access), st.access);
    out->supervised = st.supervised;
    out->restarts = st.restarts;
    out->abilities_locked = st.abilities_locked;
    put(out->version, sizeof(out->version), st.version);
    put(out->safety_gate, sizeof(out->safety_gate), st.safety_gate);
    put(out->last_crash, sizeof(out->last_crash), st.last_crash);
    return st.result;
}

static int do_load(scoreai_t c, aip_msg_load_t *m, scoreai_session_t *sess,
                   scoreai_model_info_t *info, int *pkg_err)
{
    *sess = 0;                                      /* a failed load leaves nothing to misread */
    if (info) memset(info, 0, sizeof(*info));
    aip_msg_load_t req = *m;                        /* kept to replay after a restart */
    int rc = call(c, AIP_C_LOAD, m, sizeof(*m));
    if (rc) return rc;
    if (pkg_err) *pkg_err = m->pkg_error;
    if (m->result != SCOREAI_EOK) return m->result;
    pthread_mutex_lock(&c->lk);
    if (c->nsess == c->capsess) {
        size_t cap = c->capsess ? c->capsess * 2 : 4;
        csess_t *n = realloc(c->sess, cap * sizeof(*n));
        if (!n) {
            pthread_mutex_unlock(&c->lk);
            aip_msg_unload_t u = { .session_id = m->session_id };
            call(c, AIP_C_UNLOAD, &u, sizeof(u));
            return SCOREAI_EINTERNAL;
        }
        c->sess = n;
        c->capsess = cap;
    }
    csess_t *e = &c->sess[c->nsess++];
    e->handle = ++c->next_handle;
    e->sid = m->session_id;
    e->alive = 1;
    e->load = req;
    *sess = e->handle;
    pthread_mutex_unlock(&c->lk);
    if (info) {
        memset(info, 0, sizeof(*info));
        put(info->version, sizeof(info->version), m->version);
        put(info->runtime, sizeof(info->runtime), m->runtime);
        info->domain = m->domain;
        info->input_bytes = m->input_bytes;
        info->output_bytes = m->output_bytes;
    }
    return SCOREAI_EOK;
}

int scoreai_load(scoreai_t c, const char *name, const char *constraint,
                 scoreai_session_t *sess, scoreai_model_info_t *info, int *pkg_err)
{
    if (!c || !name || !sess) return SCOREAI_EINVAL;
    aip_msg_load_t m;
    memset(&m, 0, sizeof(m));
    put(m.name, sizeof(m.name), name);
    put(m.constraint, sizeof(m.constraint), constraint ? constraint : "*");
    return do_load(c, &m, sess, info, pkg_err);
}

int scoreai_load_dev(scoreai_t c, const char *runtime, const char *path, const char *label,
                     int domain, scoreai_session_t *sess)
{
    if (!c || !runtime || !path || !sess) return SCOREAI_EINVAL;
    aip_msg_load_t m;
    memset(&m, 0, sizeof(m));
    put(m.name, sizeof(m.name), label ? label : "dev");
    put(m.dev_backend, sizeof(m.dev_backend), runtime);
    put(m.dev_path, sizeof(m.dev_path), path);
    m.flags = AIP_LOAD_DEV | (domain == SCOREAI_DOMAIN_SAFETY ? AIP_LOAD_DEV_SAFETY : 0);
    return do_load(c, &m, sess, NULL, NULL);
}

int scoreai_unload(scoreai_t c, scoreai_session_t sess)
{
    if (!c) return SCOREAI_EINVAL;
    pthread_mutex_lock(&c->lk);
    csess_t *e = find_locked(c, sess);
    if (!e) { pthread_mutex_unlock(&c->lk); return SCOREAI_ENOMODEL; }
    uint32_t sid = e->alive ? e->sid : 0;
    *e = c->sess[--c->nsess];                       /* forget it whatever the service says */
    pthread_mutex_unlock(&c->lk);
    if (!sid) return SCOREAI_EOK;                  /* it did not survive a restart */
    aip_msg_unload_t m = { .session_id = sid };
    int rc = call(c, AIP_C_UNLOAD, &m, sizeof(m));
    return rc == SCOREAI_EUNAVAIL ? SCOREAI_EOK : (rc ? rc : m.result);
}


static uint32_t inv_flags(uint32_t f)
{
    return ((f & SCOREAI_F_PARTIAL_OK) ? AIP_INV_PARTIAL_OK : 0) |
           ((f & SCOREAI_F_IN_DOMAIN) ? AIP_INV_IN_DOMAIN : 0);
}

static void copy_monitor(scoreai_result_t *res, const aip_msg_invoke_t *m)
{
    res->monitor = m->mon_flags;
    res->novelty = m->mon_novelty;
    memcpy(res->monitor_detail, m->mon_detail, sizeof(res->monitor_detail));
    res->monitor_detail[sizeof(res->monitor_detail) - 1] = '\0';   /* from the wire */
}

int scoreai_invoke(scoreai_t c, scoreai_session_t sess, const scoreai_request_t *req,
                   scoreai_result_t *res)
{
    scoreai_result_t dummy;
    if (!res) res = &dummy;
    memset(res, 0, sizeof(*res));
    if (!c || !req) return res->status = SCOREAI_EINVAL;
    size_t inl = req->input_buf ? 0 : req->input_size;
    if (inl > SCOREAI_INLINE_MAX || req->output_capacity > SCOREAI_INLINE_MAX ||
        (inl && !req->input) || (req->output_capacity && !req->output))
        return res->status = SCOREAI_EINVAL;
    if (req->input_buf && (!req->input_buf->base || req->input_size > req->input_buf->size))
        return res->status = SCOREAI_EINVAL;

    size_t hdr = sizeof(aip_msg_invoke_t);
    size_t len = hdr + inl;
    size_t cap = hdr + req->output_capacity;
    uint8_t stackbuf[1024];
    uint8_t *buf = (len > cap ? len : cap) <= sizeof(stackbuf) ? stackbuf
                                                               : malloc(len > cap ? len : cap);
    if (!buf) return res->status = SCOREAI_EINTERNAL;

    aipc_t *t;
    int trc = take(c, &t);
    if (trc) { if (buf != stackbuf) free(buf); return res->status = trc; }
    uint32_t sid = sid_of(c, sess);
    if (!sid) { if (buf != stackbuf) free(buf); return res->status = SCOREAI_ENOMODEL; }

    aip_msg_invoke_t m;
    memset(&m, 0, sizeof(m));
    m.session_id = sid;
    m.flags = inv_flags(req->flags);
    m.deadline_ns = req->deadline_ns;
    m.input_len = (uint32_t)req->input_size;
    m.output_cap = (uint32_t)req->output_capacity;
    int pass_fd = -1;
    if (req->input_buf) {
        m.flags |= AIP_INV_INPUT_SHM;
        pthread_mutex_lock(&c->lk);
        int32_t spid = c->server_pid;
        pthread_mutex_unlock(&c->lk);
        if (aipc_buf_handoff(t, req->input_buf, spid, &m.shm_handle, &pass_fd)) {
            if (buf != stackbuf) free(buf);
            return res->status = SCOREAI_EINVAL;
        }
    }
    memcpy(buf, &m, hdr);
    if (inl) memcpy(buf + hdr, req->input, inl);

    uint64_t t0 = scoreai_clock_ns();
    int rc = aipc_call(t, AIP_C_INVOKE, buf, len, cap, req->deadline_ns, pass_fd);
    res->total_ns = scoreai_clock_ns() - t0;
    if (rc && gone(rc)) {
        res->status = map_err(c, t, rc);           /* SCOREAI_EUNAVAIL; the next call reconnects */
    } else if (rc == ETIMEDOUT) {
        res->status = SCOREAI_ETIMEOUT;
    } else if (rc == EPERM || rc == EACCES) {
        res->status = SCOREAI_EDENIED;
    } else if (rc) {
        res->status = SCOREAI_EINTERNAL;
    } else {
        memcpy(&m, buf, hdr);
        res->status = m.result;
        res->latency_ns = m.latency_ns;
        res->cpu_ns = m.cpu_ns;
        res->served_prio = m.served_prio;
        copy_monitor(res, &m);
        res->queue_ns = m.queue_ns;
        res->progress = m.progress;
        res->domain = m.domain;
        size_t out = m.output_len;
        if (out > req->output_capacity) out = req->output_capacity;
        if (out && (m.result == SCOREAI_EOK || m.result == SCOREAI_EPARTIAL)) {
            memcpy(req->output, buf + hdr, out);
            res->output_size = out;
        }
    }
    if (buf != stackbuf) free(buf);
    return res->status;
}

int scoreai_invoke_async(scoreai_t c, scoreai_session_t sess, const scoreai_request_t *req,
                         const struct sigevent *event, uint32_t *ticket)
{
    if (!c || !req || !event || !ticket || req->input_buf) return SCOREAI_EINVAL;
    if (req->input_size > SCOREAI_INLINE_MAX || req->output_capacity > SCOREAI_INLINE_MAX ||
        (req->input_size && !req->input))
        return SCOREAI_EINVAL;
    aipc_t *t;
    int rc = take(c, &t);
    if (rc) return rc;
    uint32_t sid = sid_of(c, sess);
    if (!sid) return SCOREAI_ENOMODEL;

    aip_msg_invoke_async_t m;
    memset(&m, 0, sizeof(m));
    /* the kernel swaps the event for a handle only this service may deliver */
    memcpy(m.event, event, AIP_EVENT_SIZE);
    int er = aipc_event_register(t, m.event);
    if (er) return er == ENOSYS ? SCOREAI_ENOSYS : SCOREAI_EINTERNAL;
    m.inv.session_id = sid;
    m.inv.flags = inv_flags(req->flags);
    m.inv.deadline_ns = req->deadline_ns;
    m.inv.input_len = (uint32_t)req->input_size;
    m.inv.output_cap = (uint32_t)req->output_capacity;
    size_t len = sizeof(m) + req->input_size;
    uint8_t *buf = malloc(len);
    if (!buf) { aipc_event_unregister(t, m.event); return SCOREAI_EINTERNAL; }
    memcpy(buf, &m, sizeof(m));
    if (req->input_size) memcpy(buf + sizeof(m), req->input, req->input_size);
    rc = aipc_call(t, AIP_C_INVOKE_ASYNC, buf, len, sizeof(m), 0, -1);
    if (rc) {
        free(buf);
        aipc_event_unregister(t, m.event);
        return map_err(c, t, rc);
    }
    aip_msg_invoke_async_t r;
    memcpy(&r, buf, sizeof(r));
    free(buf);
    if (r.result != SCOREAI_EOK) { aipc_event_unregister(t, m.event); return r.result; }
    pthread_mutex_lock(&c->lk);
    if (c->npend == c->cappend) {
        size_t cap = c->cappend ? c->cappend * 2 : 4;
        pend_t *n = realloc(c->pend, cap * sizeof(*n));
        if (n) { c->pend = n; c->cappend = cap; }
    }
    if (c->npend < c->cappend) {
        c->pend[c->npend].ticket = r.ticket;
        memcpy(c->pend[c->npend].event, m.event, sizeof(m.event));
        c->npend++;
    }
    pthread_mutex_unlock(&c->lk);
    *ticket = r.ticket;
    return SCOREAI_EOK;
}

int scoreai_collect(scoreai_t c, uint32_t ticket, void *output, size_t cap, scoreai_result_t *res)
{
    scoreai_result_t dummy;
    if (!res) res = &dummy;
    memset(res, 0, sizeof(*res));
    if (!c || (cap && !output) || cap > SCOREAI_INLINE_MAX) return res->status = SCOREAI_EINVAL;
    aipc_t *t;
    int rc = take(c, &t);
    if (rc) return res->status = rc;
    aip_msg_collect_t m;
    memset(&m, 0, sizeof(m));
    m.ticket = ticket;
    m.r.output_cap = (uint32_t)cap;
    size_t len = sizeof(m) + cap;
    uint8_t *buf = malloc(len);
    if (!buf) return res->status = SCOREAI_EINTERNAL;
    memcpy(buf, &m, sizeof(m));
    rc = aipc_call(t, AIP_C_COLLECT, buf, sizeof(m), len, 0, -1);
    if (rc) { free(buf); return res->status = map_err(c, t, rc); }
    memcpy(&m, buf, sizeof(m));
    res->status = m.r.result;
    if (m.r.result != SCOREAI_EBUSY) {
        res->latency_ns = m.r.latency_ns;
        res->cpu_ns = m.r.cpu_ns;
        res->served_prio = m.r.served_prio;
        copy_monitor(res, &m.r);
        res->queue_ns = m.r.queue_ns;
        res->progress = m.r.progress;
        res->domain = m.r.domain;
        size_t out = m.r.output_len < cap ? m.r.output_len : cap;
        if (out && (m.r.result == SCOREAI_EOK || m.r.result == SCOREAI_EPARTIAL)) {
            memcpy(output, buf + sizeof(m), out);
            res->output_size = out;
        }
        pthread_mutex_lock(&c->lk);              /* release its registered event */
        for (size_t i = 0; i < c->npend; i++)
            if (c->pend[i].ticket == ticket) {
                aipc_event_unregister(t, c->pend[i].event);
                c->pend[i] = c->pend[--c->npend];
                break;
            }
        pthread_mutex_unlock(&c->lk);
    }
    free(buf);
    return res->status;
}

int scoreai_cancel(scoreai_t c, scoreai_session_t sess)
{
    if (!c) return SCOREAI_EINVAL;
    uint32_t sid = sid_of(c, sess);
    if (!sid) return SCOREAI_ENOMODEL;
    aip_msg_cancel_t m = { .session_id = sid, .request_id = 0 };
    int rc = call(c, AIP_C_CANCEL, &m, sizeof(m));
    return rc ? rc : m.result;
}

int scoreai_buf_alloc(scoreai_t c, size_t size, scoreai_buf_t *buf)
{
    if (!c || !buf || size == 0 || size > AIP_SHM_MAX) return SCOREAI_EINVAL;
    return aipc_buf_alloc(c->t, size, buf) ? SCOREAI_EINTERNAL : SCOREAI_EOK;
}

int scoreai_buf_seal(scoreai_t c, scoreai_buf_t *buf)
{
    if (!c || !buf) return SCOREAI_EINVAL;
    return aipc_buf_seal(c->t, buf) ? SCOREAI_EINTERNAL : SCOREAI_EOK;
}

void scoreai_buf_free(scoreai_t c, scoreai_buf_t *buf)
{
    if (c && buf) aipc_buf_free(c->t, buf);
}

static int pkg_op(scoreai_t c, uint32_t op, const char *path, const char *name,
                  const char *version, aip_msg_pkg_t *m)
{
    memset(m, 0, sizeof(*m));
    m->op = op;
    put(m->path, sizeof(m->path), path);
    put(m->name, sizeof(m->name), name);
    put(m->version, sizeof(m->version), version);
    int rc = call(c, AIP_C_PKG, m, sizeof(*m));
    pthread_mutex_lock(&c->lk);
    put(c->pkg_detail, sizeof(c->pkg_detail), rc ? "" : m->detail);
    pthread_mutex_unlock(&c->lk);
    return rc ? rc : m->result;
}

const char *scoreai_pkg_detail(scoreai_t c)
{
    return c ? c->pkg_detail : "";
}

int scoreai_connection_fd(scoreai_t c)
{
    if (!c) return -1;
    pthread_mutex_lock(&c->lk);
    int fd = c->t ? aipc_fd(c->t) : -1;
    pthread_mutex_unlock(&c->lk);
    return fd;
}

int scoreai_pkg_register(scoreai_t c, const char *dir, char *name, size_t nl,
                         char *version, size_t vl, int *pkg_err)
{
    if (!c || !dir) return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_REGISTER, dir, NULL, NULL, &m);
    if (pkg_err) *pkg_err = m.pkg_error;
    if (name && nl) put(name, nl, m.out_name);
    if (version && vl) put(version, vl, m.out_version);
    return rc;
}

int scoreai_pkg_verify(scoreai_t c, const char *name, const char *version, int *pkg_err)
{
    if (!c || !name || !version) return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_VERIFY, NULL, name, version, &m);
    if (pkg_err) *pkg_err = m.pkg_error;
    return rc;
}

int scoreai_pkg_activate(scoreai_t c, const char *name, const char *version, int *pkg_err)
{
    if (!c || !name || !version) return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_ACTIVATE, NULL, name, version, &m);
    if (pkg_err) *pkg_err = m.pkg_error;
    return rc;
}

int scoreai_pkg_rollback(scoreai_t c, const char *name, char *version, size_t vl, int *pkg_err)
{
    if (!c || !name) return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_ROLLBACK, NULL, name, NULL, &m);
    if (pkg_err) *pkg_err = m.pkg_error;
    if (version && vl) put(version, vl, m.out_version);
    return rc;
}

int scoreai_pkg_approve(scoreai_t c, const char *name, const char *version, int *pkg_err)
{
    if (!c || !name || !version) return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_APPROVE, NULL, name, version, &m);
    if (pkg_err) *pkg_err = m.pkg_error;
    return rc;
}

int scoreai_pkg_remove(scoreai_t c, const char *name, const char *version, int *pkg_err)
{
    if (pkg_err) *pkg_err = SCOREAI_PKG_OK;
    if (!c || !name || !version) return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_REMOVE, NULL, name, version, &m);
    /* A service before 0.6.10 does not know the operation and answers
     * SCOREAI_EINVAL with INVALID_ARGUMENT; one that knows it answers a bad
     * name or version with SCOREAI_EVERIFY. Say what is true. */
    if (rc == SCOREAI_EINVAL && m.pkg_error == SCOREAI_PKG_INVALID_ARGUMENT) return SCOREAI_ENOSYS;
    if (pkg_err) *pkg_err = m.pkg_error;
    return rc;
}

int scoreai_pkg_shadow(scoreai_t c, const char *name, const char *version, int *pkg_err)
{
    if (pkg_err) *pkg_err = SCOREAI_PKG_OK;
    if (!c || !name || !name[0] || !version || !version[0] || version[0] == '?') return SCOREAI_EINVAL;
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_SHADOW, NULL, name, version, &m);
    if (rc == SCOREAI_EINVAL && m.pkg_error == SCOREAI_PKG_INVALID_ARGUMENT && !m.detail[0])
        return SCOREAI_ENOSYS;          /* a service before 0.6.18 does not know the operation */
    if (pkg_err) *pkg_err = m.pkg_error;
    return rc;
}

/* The report travels as text in the reply's detail, so the protocol stays 5:
 * "on=1 v=1.1.0 vs=1.0.0 n=... agree=... k=4 ...", then "r=<i> c0 c1 ..." per
 * row of the class matrix. */
static const char *field(const char *d, const char *key)
{
    size_t kl = strlen(key);
    for (const char *p = d; (p = strstr(p, key)) != NULL; p += kl)
        if ((p == d || p[-1] == ' ') && p[kl] == '=') return p + kl + 1;
    return NULL;
}

int scoreai_pkg_shadow_report(scoreai_t c, const char *name, scoreai_shadow_report_t *r, int *pkg_err)
{
    if (pkg_err) *pkg_err = SCOREAI_PKG_OK;
    if (!c || !name || !name[0] || !r) return SCOREAI_EINVAL;
    memset(r, 0, sizeof(*r));
    aip_msg_pkg_t m;
    int rc = pkg_op(c, AIP_PKG_SHADOW, NULL, name, "?", &m);
    if (rc == SCOREAI_EINVAL && m.pkg_error == SCOREAI_PKG_INVALID_ARGUMENT && !m.detail[0]) return SCOREAI_ENOSYS;
    if (pkg_err) *pkg_err = m.pkg_error;
    if (rc != SCOREAI_EOK) return rc;
    char d[sizeof(m.detail) + 1];
    put(d, sizeof(d), m.detail);
    const char *v;
    if ((v = field(d, "on"))) r->watching = atoi(v);
    if ((v = field(d, "v"))) sscanf(v, "%31s", r->version);
    if ((v = field(d, "vs"))) sscanf(v, "%31s", r->against);
    if ((v = field(d, "n"))) r->frames = strtoull(v, NULL, 10);
    if ((v = field(d, "agree"))) r->agree = strtoull(v, NULL, 10);
    if ((v = field(d, "differ"))) r->differ = strtoull(v, NULL, 10);
    if ((v = field(d, "dropped"))) r->dropped = strtoull(v, NULL, 10);
    if ((v = field(d, "err"))) r->errors = strtoull(v, NULL, 10);
    if ((v = field(d, "queued"))) r->queued = (uint32_t)strtoul(v, NULL, 10);
    if ((v = field(d, "p99_us"))) r->p99_us = (uint32_t)strtoul(v, NULL, 10);
    if ((v = field(d, "k"))) r->classes = (uint32_t)strtoul(v, NULL, 10);
    if ((v = field(d, "dmax"))) r->max_diff = (float)strtod(v, NULL);
    if (r->classes > 8) r->classes = 8;
    for (uint32_t i = 0; i < r->classes; i++) {
        char q[16];
        snprintf(q, sizeof(q), "?r%u", i);
        if (pkg_op(c, AIP_PKG_SHADOW, NULL, name, q, &m) != SCOREAI_EOK) break;
        put(d, sizeof(d), m.detail);
        const char *p = strchr(d, ' ');
        for (uint32_t k = 0; p && k < r->classes; k++) {
            char *end;
            r->matrix[i][k] = (uint32_t)strtoul(p, &end, 10);
            p = end;
        }
    }
    return SCOREAI_EOK;
}

int scoreai_pkg_list(scoreai_t c, uint32_t index, scoreai_pkg_info_t *info, uint32_t *count)
{
    if (!c) return SCOREAI_EINVAL;
    aip_msg_pkg_list_t m;
    memset(&m, 0, sizeof(m));
    m.index = index;
    int rc = call(c, AIP_C_PKG_LIST, &m, sizeof(m));
    if (rc) return rc;
    if (count) *count = m.count;
    if (m.result == SCOREAI_EOK && info) {
        memset(info, 0, sizeof(*info));
        put(info->name, sizeof(info->name), m.name);
        put(info->version, sizeof(info->version), m.version);
        info->state = m.state;
        info->lkg = m.lkg;
        put(info->runtime, sizeof(info->runtime), m.runtime);
        put(info->key_id, sizeof(info->key_id), m.key_id);
    }
    return m.result;
}

int scoreai_model_stats(scoreai_t c, uint32_t index, scoreai_model_stats_t *st, uint32_t *count)
{
    if (!c) return SCOREAI_EINVAL;
    aip_msg_model_stats_t m;
    memset(&m, 0, sizeof(m));
    m.index = index;
    int rc = call(c, AIP_C_MODEL_STATS, &m, sizeof(m));
    if (rc) return rc;
    if (count) *count = m.count;
    if (m.result == SCOREAI_EOK && st) {
        memset(st, 0, sizeof(*st));
        put(st->name, sizeof(st->name), m.name);
        put(st->version, sizeof(st->version), m.version);
        put(st->runtime, sizeof(st->runtime), m.runtime);
        st->domain = m.domain;
        st->sessions = m.sessions;
        st->busy = m.busy;
        st->invokes = m.invokes;
        st->ok = m.ok;
        st->timeouts = m.timeouts;
        st->partials = m.partials;
        st->cancels = m.cancels;
        st->errors = m.errors;
        st->p50_ns = m.p50_ns;
        st->p99_ns = m.p99_ns;
        st->max_ns = m.max_ns;
        st->last_ns = m.last_ns;
        st->model_bytes = m.model_bytes;
        st->cpu_ns = m.cpu_ns;
        st->last_prio = m.last_prio;
        st->last_client_prio = m.last_client_prio;
        st->monitored = m.monitored;
        st->mon_enforce = m.mon_enforce;
        st->mon_checked = m.mon_checked;
        st->mon_bounds = m.mon_bounds;
        st->mon_novel = m.mon_novel;
        st->mon_refused = m.mon_refused;
        put(st->mon_last, sizeof(st->mon_last), m.mon_last);
    }
    return m.result;
}

uint64_t scoreai_clock_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

uint64_t scoreai_deadline_from_ms(uint32_t ms) { return scoreai_clock_ns() + (uint64_t)ms * 1000000ull; }
uint64_t scoreai_deadline_from_us(uint64_t us) { return scoreai_clock_ns() + us * 1000ull; }

const char *scoreai_strerror(int code)
{
    switch (code) {
    case SCOREAI_EOK:       return "success";
    case SCOREAI_ETIMEOUT:  return "deadline reached, no result";
    case SCOREAI_EDENIED:   return "denied by the access policy";
    case SCOREAI_ENOMODEL:  return "no such session or model";
    case SCOREAI_EBUSY:     return "busy (request in flight or quota reached)";
    case SCOREAI_EBACKEND:  return "runtime error";
    case SCOREAI_EINVAL:    return "invalid argument";
    case SCOREAI_ECANCEL:   return "cancelled";
    case SCOREAI_EINTERNAL: return "service or transport error";
    case SCOREAI_EPARTIAL:  return "deadline reached, partial result";
    case SCOREAI_EVERIFY:   return "package lifecycle refused";
    case SCOREAI_ENOSYS:    return "not supported by this build";
    case SCOREAI_EUNAVAIL:  return "service unavailable (restarting?); the next call reconnects";
    case SCOREAI_EVERSION:  return "client and service speak different protocol versions";
    case SCOREAI_EDOMAIN:   return "input outside the model's trained domain";
    default:                return "unknown error";
    }
}

const char *scoreai_pkg_strerror(int e)
{
    static const char *n[] = {
        "OK", "INVALID_PACKAGE", "IDENTITY_CONFLICT", "STORAGE_ERROR", "NOT_FOUND",
        "SIGNATURE_INVALID", "HASH_MISMATCH", "RUNTIME_INCOMPATIBLE", "NOT_VERIFIED",
        "NO_ROLLBACK_TARGET", "ROLLBACK_FORBIDDEN", "NO_ACTIVE_VERSION",
        "VERSION_UNSATISFIED", "INVALID_ARGUMENT", "BUDGET_EXCEEDED", "VERSION_IN_USE", "SHADOW_PENDING"
    };
    return (e >= 0 && e < (int)(sizeof(n) / sizeof(n[0]))) ? n[e] : "UNKNOWN";
}

const char *scoreai_pkg_state_name(uint32_t s)
{
    switch (s) {
    case 1: return "registered";
    case 2: return "verified";
    case 3: return "active";
    case 4: return "inactive";
    default: return "?";
    }
}
