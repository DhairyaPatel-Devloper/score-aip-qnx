/*
 * scoreai.c - client library of the score-aip service (transport independent)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "scoreai.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "aip_proto.h"
#include "aipc.h"

struct scoreai_conn {
    aipc_t  *t;
    int32_t  server_pid;
};

static void put(char *dst, size_t cap, const char *src)
{
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int call(scoreai_t c, int cmd, void *msg, size_t len)
{
    int rc = aipc_call(c->t, cmd, msg, len, len, 0, -1);
    if (rc == EPERM || rc == EACCES) return SCOREAI_EDENIED;
    if (rc == ENOSYS) return SCOREAI_ENOSYS;
    return rc ? SCOREAI_EINTERNAL : SCOREAI_EOK;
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
        return (err == EACCES || err == EPERM) ? SCOREAI_EDENIED : SCOREAI_EINTERNAL;
    }
    aip_msg_status_t st;
    memset(&st, 0, sizeof(st));
    if (call(c, AIP_C_STATUS, &st, sizeof(st)) == SCOREAI_EOK) c->server_pid = st.server_pid;
    *conn = c;
    return SCOREAI_EOK;
}

void scoreai_close(scoreai_t c)
{
    if (!c) return;
    aipc_close(c->t);
    free(c);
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
    return st.result;
}

static int do_load(scoreai_t c, aip_msg_load_t *m, scoreai_session_t *sess,
                   scoreai_model_info_t *info, int *pkg_err)
{
    int rc = call(c, AIP_C_LOAD, m, sizeof(*m));
    if (rc) return rc;
    if (pkg_err) *pkg_err = m->pkg_error;
    if (m->result != SCOREAI_EOK) return m->result;
    *sess = m->session_id;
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
    aip_msg_unload_t m = { .session_id = sess };
    int rc = call(c, AIP_C_UNLOAD, &m, sizeof(m));
    return rc ? rc : m.result;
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

    aip_msg_invoke_t m;
    memset(&m, 0, sizeof(m));
    m.session_id = sess;
    m.flags = (req->flags & SCOREAI_F_PARTIAL_OK) ? AIP_INV_PARTIAL_OK : 0;
    m.deadline_ns = req->deadline_ns;
    m.input_len = (uint32_t)req->input_size;
    m.output_cap = (uint32_t)req->output_capacity;
    int pass_fd = -1;
    if (req->input_buf) {
        m.flags |= AIP_INV_INPUT_SHM;
        if (aipc_buf_handoff(c->t, req->input_buf, c->server_pid, &m.shm_handle, &pass_fd)) {
            if (buf != stackbuf) free(buf);
            return res->status = SCOREAI_EINVAL;
        }
    }
    memcpy(buf, &m, hdr);
    if (inl) memcpy(buf + hdr, req->input, inl);

    uint64_t t0 = scoreai_clock_ns();
    int rc = aipc_call(c->t, AIP_C_INVOKE, buf, len, cap, req->deadline_ns, pass_fd);
    res->total_ns = scoreai_clock_ns() - t0;
    if (rc == ETIMEDOUT) {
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

int scoreai_cancel(scoreai_t c, scoreai_session_t sess)
{
    if (!c) return SCOREAI_EINVAL;
    aip_msg_cancel_t m = { .session_id = sess, .request_id = 0 };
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
    return rc ? rc : m->result;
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
    default:                return "unknown error";
    }
}

const char *scoreai_pkg_strerror(int e)
{
    static const char *n[] = {
        "OK", "INVALID_PACKAGE", "IDENTITY_CONFLICT", "STORAGE_ERROR", "NOT_FOUND",
        "SIGNATURE_INVALID", "HASH_MISMATCH", "RUNTIME_INCOMPATIBLE", "NOT_VERIFIED",
        "NO_ROLLBACK_TARGET", "ROLLBACK_FORBIDDEN", "NO_ACTIVE_VERSION",
        "VERSION_UNSATISFIED", "INVALID_ARGUMENT"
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
