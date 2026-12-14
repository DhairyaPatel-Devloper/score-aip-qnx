/*
 * aip_server_qnx.c - score-aip as a QNX OS 8.0 resource manager
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * /dev/score/aip is a resource manager (resmgr_attach + a thread pool).
 * libscoreai talks to it with devctlv(). What this build uses that the
 * Linux build cannot:
 *
 *  - Message-driven priority inheritance. The pool thread that receives a
 *    safety-domain request runs it inline at the sending client's priority,
 *    so a priority-30 perception client is served at priority 30 and a
 *    priority-10 logger at 10, with no priority inversion through the service.
 *  - Deferred replies. A QM-domain request (the LLM planner) returns
 *    _RESMGR_NOREPLY; a budgeted SCHED_SPORADIC worker answers later with
 *    MsgReplyv(). The receiving thread is free again at once.
 *  - The kernel unblock pulse. A client's TimerTimeout() deadline reaches us
 *    as io_unblock while the client stays reply-blocked (the resmgr channel
 *    has _NTO_CHF_UNBLOCK). We stop the job at its next safe point and the
 *    client still gets a well-formed reply: ETIMEOUT, or with
 *    SCOREAI_F_PARTIAL_OK the tokens produced so far.
 *  - secpol permissions (class scoreai: load invoke lifecycle admin) checked
 *    against the kernel-filled _msg_info of every message.
 *  - Shared-memory handles (shm_create_handle on the client, bound to this
 *    PID, read-only) for inputs above the 16 KiB inline limit.
 *  - Everything is a file: /dev/score/status is a second pathname whose read
 *    handler renders live service, model and package state, so
 *    `cat /dev/score/status` works from any shell, script or tool.
 *  - slog2: the service logs to the system logger (slog2info -b score-aip).
 *  - Evidence, not just claims: while serving, the core reads the thread's
 *    sched_curpriority (PRIO and FROM in the status file show inheritance)
 *    and its per-thread CPU clock (what each model really costs).
 *
 * Two rules keep the transaction bookkeeping honest:
 *  1. Only this file ever replies to an rcvid it received. The unblock
 *     handler never falls back to iofunc_unblock_default(): replying EINTR
 *     there would let the client send its next request (often with the same
 *     rcvid) while our worker still holds the old one.
 *  2. Jobs leave the core's active list before their reply is sent
 *     (aip_core.c), so an unblock pulse can never cancel a finished job that
 *     happens to share a reused rcvid.
 */
#include <errno.h>
#include <stdarg.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/iofunc.h>
#include <sys/dispatch.h>
#include <sys/resmgr.h>
#include <sys/neutrino.h>
#include <sys/trace.h>          /* _NTO_TRACE_USERFIRST: the trace base in trace_identity() */
#include <devctl.h>

#ifdef AIP_HAVE_SLOG2
#include <sys/slog2.h>
#endif

#include <sys/procmgr.h>

#include "aip_access_qnx.h"
#include "aip_blackbox.h"
#include "aip_core.h"
#include "aip_heartbeat.h"
#include "aip_nocode.h"
#include "aip_util.h"
#include "scoreai.h"

#define AIP_DEVICE_PATH "/dev/score/aip"

typedef __typeof__(((resmgr_context_t *)0)->rcvid) aip_rcvid_t;

static aip_core_t *g_core;
static char g_access[64];
static uint64_t g_qm_cpus;     /* -Q cpu=: for the trace identity event */
static iofunc_attr_t g_attr;

/* ---- open file (OCB) -> core connection ---------------------------- */
/* A connection is created on the first devctl of an OCB and closed when the
 * OCB is. Pool threads run handlers concurrently with the attribute lock
 * released, so close_ocb can race a handler on the same OCB: the entry
 * counts its users and the last one out closes the connection. */
/* Asynchronous requests of one connection: results waiting to be collected.
 * Counted references: the OCB entry holds one, each running async job one,
 * so a job that finishes after its client closed never touches freed
 * memory (g_async_mtx guards every field). */
typedef struct async_done {
    uint32_t           ticket;
    aip_msg_invoke_t   hdr;          /* result, as an invoke reply */
    struct async_done *next;
    uint8_t            out[];        /* hdr.output_len bytes */
} async_done_t;

typedef struct {
    int           refs;
    int           closed;            /* the client closed: keep nothing more */
    unsigned      ndone;
    async_done_t *done;
} async_sink_t;

#define ASYNC_DONE_MAX 32           /* uncollected results kept per connection */
#define AIP_ASYNC_KEY  (1ull << 62)  /* job keys that can never be an rcvid */
static pthread_mutex_t g_async_mtx = PTHREAD_MUTEX_INITIALIZER;
static uint32_t g_next_ticket;

static void sink_unref_locked(async_sink_t *s)
{
    if (--s->refs > 0) return;
    for (async_done_t *d = s->done, *n; d; d = n) { n = d->next; free(d); }
    free(s);
}

typedef struct ocb_ent {
    const void     *ocb;
    aip_conn_t     *conn;
    int             users;
    int             closing;
    async_sink_t   *sink;            /* created by the first async request */
    struct ocb_ent *next;
} ocb_ent_t;

/* Close a connection: no more async results are kept for it, its jobs are
 * cancelled (core), then the entry's reference to the sink is dropped. */
static void ent_close(ocb_ent_t *e)
{
    if (e->sink) {
        pthread_mutex_lock(&g_async_mtx);
        e->sink->closed = 1;
        pthread_mutex_unlock(&g_async_mtx);
    }
    aip_conn_close(g_core, e->conn);       /* cancels its queued and running jobs */
    if (e->sink) {
        pthread_mutex_lock(&g_async_mtx);
        sink_unref_locked(e->sink);
        pthread_mutex_unlock(&g_async_mtx);
    }
    free(e);
}

#define MAP_BUCKETS 64
static ocb_ent_t *g_map[MAP_BUCKETS];
static pthread_mutex_t g_map_mtx = PTHREAD_MUTEX_INITIALIZER;

static unsigned map_hash(const void *p)
{
    uintptr_t v = (uintptr_t)p;
    return (unsigned)((v >> 4) ^ (v >> 12)) % MAP_BUCKETS;
}

static ocb_ent_t *find_live_locked(const void *ocb)
{
    for (ocb_ent_t *e = g_map[map_hash(ocb)]; e; e = e->next)
        if (e->ocb == ocb && !e->closing) return e;
    return NULL;
}

static void remove_locked(ocb_ent_t *e)
{
    for (ocb_ent_t **pp = &g_map[map_hash(e->ocb)]; *pp; pp = &(*pp)->next)
        if (*pp == e) { *pp = e->next; return; }
}

static ocb_ent_t *ent_get(resmgr_context_t *ctp, const void *ocb)
{
    pthread_mutex_lock(&g_map_mtx);
    ocb_ent_t *e = find_live_locked(ocb);
    if (!e && (e = calloc(1, sizeof(*e))) != NULL) {
        aip_client_id_t id = { ctp->info.pid, 0, 0 };
        e->conn = aip_conn_open(g_core, &id);
        if (!e->conn) {
            free(e);
            e = NULL;
        } else {
            e->ocb = ocb;
            unsigned h = map_hash(ocb);
            e->next = g_map[h];
            g_map[h] = e;
        }
    }
    if (e) e->users++;
    pthread_mutex_unlock(&g_map_mtx);
    return e;
}

static void ent_put(ocb_ent_t *e)
{
    pthread_mutex_lock(&g_map_mtx);
    int last = --e->users == 0 && e->closing;
    if (last) remove_locked(e);
    pthread_mutex_unlock(&g_map_mtx);
    if (last) ent_close(e);
}

static int qnx_close_ocb(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *ocb)
{
    pthread_mutex_lock(&g_map_mtx);
    ocb_ent_t *e = find_live_locked(ocb);
    int now = 0;
    if (e) {
        e->closing = 1;
        if (e->users == 0) {
            remove_locked(e);
            now = 1;
        }
    }
    pthread_mutex_unlock(&g_map_mtx);
    if (now) ent_close(e);
    return iofunc_close_ocb_default(ctp, reserved, ocb);
}

/* ---- replies ------------------------------------------------------- */

/* Reply [devctl reply header][a][b] to a devctlv() client. */
static int reply_devctl(aip_rcvid_t rcvid, const void *a, size_t alen, const void *b, size_t blen)
{
    struct _io_devctl_reply o;
    iov_t iov[3];
    memset(&o, 0, sizeof(o));
    o.ret_val = 0;
    o.nbytes = (uint32_t)(alen + blen);
    SETIOV(&iov[0], &o, sizeof(o));
    SETIOV(&iov[1], (void *)a, alen);
    SETIOV(&iov[2], (void *)b, blen);
    return MsgReplyv(rcvid, EOK, iov, blen ? 3 : 2);
}

static size_t payload_len(long long total, size_t header)
{
    return total > (long long)header ? (size_t)(total - (long long)header) : 0;
}

/* Read the fixed request struct that follows the devctl header. */
static int read_req(resmgr_context_t *ctp, void *m, size_t len)
{
    if (payload_len((long long)ctp->info.srcmsglen, sizeof(struct _io_devctl)) < len) return 0;
    if (payload_len((long long)ctp->info.dstmsglen, sizeof(struct _io_devctl_reply)) < len) return 0;
    return resmgr_msgread(ctp, m, len, sizeof(struct _io_devctl)) == (ssize_t)len;
}

/* ---- invoke -------------------------------------------------------- */

typedef struct qjob {
    aip_job_t        job;
    aip_rcvid_t      rcvid;
    void            *map;          /* shared input mapping, if any */
    size_t           map_len;
    aip_msg_invoke_t hdr;
    /* asynchronous requests: the client's registered event and where the
     * result goes; rcvid is then only used to deliver the event */
    int              async;
    uint32_t         ticket;
    struct sigevent  event;
    async_sink_t    *sink;
    uint8_t          data[];       /* inline input, then the output buffer */
} qjob_t;

static void qjob_reply_free(qjob_t *q)
{
    aip_job_t *j = &q->job;
    q->hdr.result = j->result;
    q->hdr.output_len = j->out_len;
    q->hdr.latency_ns = j->latency_ns;
    q->hdr.cpu_ns = j->cpu_ns;
    q->hdr.served_prio = j->served_prio;
    q->hdr.mon_flags = j->mon_flags;
    q->hdr.mon_novelty = j->mon_novelty;
    memcpy(q->hdr.mon_detail, j->mon_detail, sizeof(q->hdr.mon_detail));
    q->hdr.queue_ns = j->queue_ns;
    q->hdr.progress = j->progress;
    q->hdr.domain = j->domain;
    if (reply_devctl(q->rcvid, &q->hdr, sizeof(q->hdr), j->out, j->out_len) == -1 && aip_verbose)
        aip_log("reply to rcvid %ld failed: %s (client gone)", (long)q->rcvid, strerror(errno));
    if (q->map) munmap(q->map, q->map_len);
    free(q);
}

/* An async request has ended: keep its result for scoreai_collect() and send
 * the client its pulse. The reply to the request itself went out long ago;
 * the saved rcvid only names the client for MsgDeliverEvent(), and the kernel
 * delivers only the event the client registered for this connection. */
static void async_finish(qjob_t *q)
{
    aip_job_t *j = &q->job;
    async_done_t *d = malloc(sizeof(*d) + j->out_len);
    struct sigevent ev = q->event;
    int deliver = 0;
    pthread_mutex_lock(&g_async_mtx);
    async_sink_t *s = q->sink;
    if (d && !s->closed && s->ndone < ASYNC_DONE_MAX) {
        d->ticket = q->ticket;
        d->hdr = q->hdr;
        d->hdr.result = j->result;
        d->hdr.output_len = j->out_len;
        d->hdr.latency_ns = j->latency_ns;
        d->hdr.cpu_ns = j->cpu_ns;
        d->hdr.served_prio = j->served_prio;
        d->hdr.mon_flags = j->mon_flags;
        d->hdr.mon_novelty = j->mon_novelty;
        memcpy(d->hdr.mon_detail, j->mon_detail, sizeof(d->hdr.mon_detail));
        d->hdr.queue_ns = j->queue_ns;
        d->hdr.progress = j->progress;
        d->hdr.domain = j->domain;
        memcpy(d->out, j->out, j->out_len);
        d->next = s->done;
        s->done = d;
        s->ndone++;
        d = NULL;
        deliver = 1;
    }
    sink_unref_locked(s);
    pthread_mutex_unlock(&g_async_mtx);
    free(d);
    if (deliver) {
        if (ev.sigev_notify & SIGEV_FLAG_UPDATEABLE) ev.sigev_value.sival_int = (int)q->ticket;
        if (MsgDeliverEvent(q->rcvid, &ev) == -1)
            aip_log("async ticket %u: pulse not delivered: %s", q->ticket, strerror(errno));
    }
    free(q);
}

/* QM jobs: called once by a SCHED_SPORADIC worker, or by a canceller. */
static void qm_complete(aip_job_t *j)
{
    qjob_t *q = (qjob_t *)j->tctx;
    if (q->async) async_finish(q);
    else qjob_reply_free(q);
}

/* Map a client's single-use, read-only handle to its input buffer. The handle
 * was created for this PID only (shm_create_handle on the client). */
static int map_handle(uint64_t wire, uint32_t len, void **map)
{
    shm_handle_t h;
    _Static_assert(sizeof(h) <= sizeof(wire), "shm_handle_t must fit the wire field");
    memset(&h, 0, sizeof(h));
    memcpy(&h, &wire, sizeof(h));
    int fd = shm_open_handle(h, O_RDONLY);
    if (fd < 0) return SCOREAI_EINVAL;
    struct stat st;
    if (fstat(fd, &st) != 0 || (uint64_t)st.st_size < len) {
        close(fd);
        return SCOREAI_EINVAL;
    }
    void *p = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) return SCOREAI_EINTERNAL;
    *map = p;
    return SCOREAI_EOK;
}

static int refuse_invoke(aip_rcvid_t rcvid, aip_msg_invoke_t *h, int32_t result)
{
    h->result = result;
    h->output_len = 0;
    reply_devctl(rcvid, h, sizeof(*h), NULL, 0);
    return _RESMGR_NOREPLY;
}

static int do_invoke(resmgr_context_t *ctp, ocb_ent_t *e)
{
    const size_t off = sizeof(struct _io_devctl);
    size_t sent = payload_len((long long)ctp->info.srcmsglen, off);
    size_t room = payload_len((long long)ctp->info.dstmsglen, sizeof(struct _io_devctl_reply));
    aip_msg_invoke_t h;

    if (sent < sizeof(h) || room < sizeof(h)) return EINVAL;
    if (resmgr_msgread(ctp, &h, sizeof(h), off) != (ssize_t)sizeof(h)) return EFAULT;
    if (!aip_access_check(&ctp->info, AIP_PERM_INVOKE)) {
        aip_core_count_denial(g_core);
        return refuse_invoke(ctp->rcvid, &h, SCOREAI_EDENIED);
    }
    int shm = (h.flags & AIP_INV_INPUT_SHM) != 0;
    uint32_t inl = shm ? 0 : h.input_len;
    uint32_t cap = h.output_cap > AIP_INLINE_MAX ? AIP_INLINE_MAX : h.output_cap;
    if (cap > room - sizeof(h)) cap = (uint32_t)(room - sizeof(h));
    if ((!shm && (h.input_len > AIP_INLINE_MAX || sent < sizeof(h) + h.input_len)) ||
        (shm && (h.input_len == 0 || h.input_len > AIP_SHM_MAX)))
        return refuse_invoke(ctp->rcvid, &h, SCOREAI_EINVAL);

    qjob_t *q = calloc(1, sizeof(*q) + inl + cap);
    if (!q) return ENOMEM;
    q->rcvid = ctp->rcvid;
    q->hdr = h;
    aip_job_t *j = &q->job;
    if (shm) {
        int r = map_handle(h.shm_handle, h.input_len, &q->map);
        if (r != SCOREAI_EOK) {
            free(q);
            return refuse_invoke(ctp->rcvid, &h, r);
        }
        q->map_len = h.input_len;
        j->in = q->map;
    } else {
        if (inl && resmgr_msgread(ctp, q->data, inl, off + sizeof(h)) != (ssize_t)inl) {
            free(q);
            return EFAULT;
        }
        j->in = q->data;
    }
    j->in_len = h.input_len;
    j->out = q->data + inl;
    j->out_cap = cap;
    j->conn = e->conn;
    j->key = (uint64_t)ctp->rcvid;          /* what the unblock pulse will name */
    j->session_id = h.session_id;
    j->flags = h.flags;
    j->deadline_ns = h.deadline_ns;
    j->client_prio = ctp->info.priority;    /* safety jobs already run at it */
    j->complete = qm_complete;
    j->tctx = q;
    if (aip_core_submit(g_core, j) == AIP_SUBMIT_DONE) qjob_reply_free(q);
    /* else: queued for a QM worker, which replies with MsgReplyv() later */
    return _RESMGR_NOREPLY;
}

/* Start a request and answer at once with a ticket; async_finish() sends the
 * client its registered pulse when the request ends. */
static int do_invoke_async(resmgr_context_t *ctp, ocb_ent_t *e)
{
    _Static_assert(sizeof(struct sigevent) <= AIP_EVENT_BYTES, "sigevent must fit the wire field");
    const size_t off = sizeof(struct _io_devctl);
    size_t sent = payload_len((long long)ctp->info.srcmsglen, off);
    size_t room = payload_len((long long)ctp->info.dstmsglen, sizeof(struct _io_devctl_reply));
    aip_msg_invoke_async_t m;

    if (sent < sizeof(m) || room < sizeof(m)) return EINVAL;
    if (resmgr_msgread(ctp, &m, sizeof(m), off) != (ssize_t)sizeof(m)) return EFAULT;
    m.ticket = 0;
    if (!aip_access_check(&ctp->info, AIP_PERM_INVOKE)) {
        aip_core_count_denial(g_core);
        m.result = SCOREAI_EDENIED;
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    aip_msg_invoke_t h = m.inv;
    uint32_t cap = h.output_cap > AIP_INLINE_MAX ? AIP_INLINE_MAX : h.output_cap;
    if ((h.flags & AIP_INV_INPUT_SHM) || h.input_len > AIP_INLINE_MAX || sent < sizeof(m) + h.input_len) {
        m.result = SCOREAI_EINVAL;
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    qjob_t *q = calloc(1, sizeof(*q) + h.input_len + cap);
    if (!q) return ENOMEM;
    if (h.input_len && resmgr_msgread(ctp, q->data, h.input_len, off + sizeof(m)) != (ssize_t)h.input_len) {
        free(q);
        return EFAULT;
    }
    pthread_mutex_lock(&g_async_mtx);
    if (!e->sink && (e->sink = calloc(1, sizeof(*e->sink))) != NULL) e->sink->refs = 1;
    if (e->sink) {
        e->sink->refs++;                    /* this job's reference */
        if (++g_next_ticket == 0) ++g_next_ticket;
        q->ticket = g_next_ticket;
    }
    pthread_mutex_unlock(&g_async_mtx);
    if (!e->sink) { free(q); return ENOMEM; }
    q->rcvid = ctp->rcvid;
    q->hdr = h;
    q->async = 1;
    q->sink = e->sink;
    memcpy(&q->event, m.event, sizeof(q->event));
    aip_job_t *j = &q->job;
    j->in = q->data;
    j->in_len = h.input_len;
    j->out = q->data + h.input_len;
    j->out_cap = cap;
    j->conn = e->conn;
    j->key = AIP_ASYNC_KEY | q->ticket;     /* never an rcvid: the client's next message may reuse it */
    j->session_id = h.session_id;
    j->flags = h.flags;
    j->deadline_ns = h.deadline_ns;
    j->client_prio = ctp->info.priority;
    j->complete = qm_complete;
    j->tctx = q;
    m.ticket = q->ticket;
    m.result = SCOREAI_EOK;
    if (aip_core_submit(g_core, j) == AIP_SUBMIT_DONE) {
        /* ran inline (safety domain) or was refused before queueing */
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        async_finish(q);
        return _RESMGR_NOREPLY;
    }
    reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
    return _RESMGR_NOREPLY;
}

/* Hand over a finished async result once; SCOREAI_EBUSY if it has not
 * finished (or the ticket is unknown or already collected). */
static int do_collect(resmgr_context_t *ctp, ocb_ent_t *e)
{
    size_t room = payload_len((long long)ctp->info.dstmsglen, sizeof(struct _io_devctl_reply));
    aip_msg_collect_t m;
    if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
    uint32_t cap = m.r.output_cap > AIP_INLINE_MAX ? AIP_INLINE_MAX : m.r.output_cap;
    if (cap > room - sizeof(m)) cap = (uint32_t)(room - sizeof(m));
    async_done_t *d = NULL;
    pthread_mutex_lock(&g_async_mtx);
    if (e->sink)
        for (async_done_t **pp = &e->sink->done; *pp; pp = &(*pp)->next)
            if ((*pp)->ticket == m.ticket) {
                d = *pp;
                *pp = d->next;
                e->sink->ndone--;
                break;
            }
    pthread_mutex_unlock(&g_async_mtx);
    if (!d) {
        memset(&m.r, 0, sizeof(m.r));
        m.r.result = SCOREAI_EBUSY;
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    m.r = d->hdr;
    uint32_t n = d->hdr.output_len < cap ? d->hdr.output_len : cap;
    m.r.output_len = n;
    reply_devctl(ctp->rcvid, &m, sizeof(m), d->out, n);
    free(d);
    return _RESMGR_NOREPLY;
}

/* ---- the safety lane: a custom ability ----------------------------- */
/* Who may open a session on a safety-domain model is not a flag the client
 * sends: it is an ability the kernel keeps for each process. The service
 * creates "scoreai/safety" at start-up (procmgr_ability_create()), held by
 * root processes by default; a security policy or a parent that drops root
 * grants it to others. Each safety load is checked with
 * ConnectClientInfoAble() on the sender's connection, which the client
 * cannot forge. Without it an infotainment app could open the safety model,
 * use up its sessions or hold its runtime while the brake loop waits. */
#define AIP_SAFETY_ABILITY "scoreai/safety"
static int g_safety_able = -1;
static unsigned g_locked;          /* abilities given up after start-up */
static int g_nocode;               /* -X: no new code after start-up */

static void safety_gate_init(char *desc, size_t len)
{
    int id = procmgr_ability_create(AIP_SAFETY_ABILITY, PROCMGR_ADN_ROOT);
    if (id < 0) {
        aip_log("safety gate: cannot create ability %s: %s; the safety lane is open to every client allowed to load",
                AIP_SAFETY_ABILITY, strerror(-id));
        snprintf(desc, len, "every client allowed to load (no ability: %s)", strerror(-id));
        return;
    }
    g_safety_able = id;
    snprintf(desc, len, "ability %s (root by default, others by policy)", AIP_SAFETY_ABILITY);
}

static int safety_allowed(resmgr_context_t *ctp)
{
    if (g_safety_able < 0) return 1;
    struct _client_able able;
    memset(&able, 0, sizeof(able));
    able.ability = (unsigned)g_safety_able;
    if (ConnectClientInfoAble(ctp->info.scoid, NULL, 0, &able, 1) == -1) {
        aip_log("safety gate: ConnectClientInfoAble: %s (refused)", strerror(errno));
        return 0;                                   /* fail closed */
    }
    return able.flags != 0;
}

/* ---- devctl -------------------------------------------------------- */

static int cmd_of(int dcmd)
{
    switch ((unsigned)dcmd) {
    case (unsigned)AIP_CMD_STATUS:      return AIP_C_STATUS;
    case (unsigned)AIP_CMD_LOAD:        return AIP_C_LOAD;
    case (unsigned)AIP_CMD_UNLOAD:      return AIP_C_UNLOAD;
    case (unsigned)AIP_CMD_INVOKE:      return AIP_C_INVOKE;
    case (unsigned)AIP_CMD_CANCEL:      return AIP_C_CANCEL;
    case (unsigned)AIP_CMD_MODEL_STATS: return AIP_C_MODEL_STATS;
    case (unsigned)AIP_CMD_PKG:         return AIP_C_PKG;
    case (unsigned)AIP_CMD_PKG_LIST:    return AIP_C_PKG_LIST;
    case (unsigned)AIP_CMD_INVOKE_ASYNC: return AIP_C_INVOKE_ASYNC;
    case (unsigned)AIP_CMD_COLLECT:     return AIP_C_COLLECT;
    case (unsigned)AIP_CMD_HELLO:       return AIP_C_HELLO;
    default:                            return -1;   /* also: struct size mismatch */
    }
}

/* Makes a kernel trace self-describing: which process is score-aip, which
 * event codes are ours (base), where the QM workers may run. Emitted when
 * someone asks for status, so a trace window can be labelled on demand. */
static void trace_identity(void)
{
    char b[160];
    snprintf(b, sizeof(b), "score-aip %s trace=1 base=%d pid=%d qm_cpus=0x%llx",
             SCOREAI_VERSION_STRING, (int)_NTO_TRACE_USERFIRST, (int)getpid(),
             (unsigned long long)g_qm_cpus);
    aip_platform_trace_str(AIP_TR_ID, b);
}

static int handle(resmgr_context_t *ctp, ocb_ent_t *e, int cmd)
{
    switch (cmd) {
    case AIP_C_INVOKE:
        return do_invoke(ctp, e);
    case AIP_C_INVOKE_ASYNC:
        return do_invoke_async(ctp, e);
    case AIP_C_COLLECT:
        return do_collect(ctp, e);
    case AIP_C_HELLO: {
        aip_msg_hello_t h;
        if (!read_req(ctp, &h, sizeof(h))) return EINVAL;
        aip_core_hello(g_core, &h, aip_conn_id(e->conn));
        reply_devctl(ctp->rcvid, &h, sizeof(h), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_STATUS: {
        trace_identity();
        aip_msg_status_t st;
        if (payload_len((long long)ctp->info.dstmsglen, sizeof(struct _io_devctl_reply)) < sizeof(st))
            return EINVAL;
        aip_core_status(g_core, &st);
        aip_strlcpy(st.access, g_access, sizeof(st.access));
        reply_devctl(ctp->rcvid, &st, sizeof(st), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_LOAD: {
        aip_msg_load_t m;
        if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
        if (!aip_access_check(&ctp->info, AIP_PERM_LOAD) ||
            ((m.flags & AIP_LOAD_DEV) && !aip_access_check(&ctp->info, AIP_PERM_ADMIN))) {
            aip_core_count_denial(g_core);
            m.result = SCOREAI_EDENIED;
        } else if (aip_core_domain_of(g_core, &m) == AIP_DOMAIN_SAFETY && !safety_allowed(ctp)) {
            char name[AIP_NAME_MAX];
            aip_field(name, sizeof(name), m.name, sizeof(m.name));
            aip_log("safety gate: pid %d lacks ability %s; may not open safety model %s",
                    (int)ctp->info.pid, AIP_SAFETY_ABILITY, name);
            aip_bb_record(AIP_BB_DENY, (int32_t)ctp->info.pid, 0, AIP_DOMAIN_SAFETY, name, SCOREAI_EDENIED, 0, 0);
            aip_core_count_denial(g_core);
            m.result = SCOREAI_EDENIED;
        } else {
            m.result = aip_core_load(g_core, e->conn, &m);
        }
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_UNLOAD: {
        aip_msg_unload_t m;
        if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
        m.result = aip_core_unload(g_core, e->conn, m.session_id);
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_CANCEL: {
        aip_msg_cancel_t m;
        if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
        m.result = aip_core_cancel_session(g_core, e->conn, m.session_id);
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_MODEL_STATS: {
        aip_msg_model_stats_t m;
        if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
        m.result = aip_core_model_stats(g_core, &m);
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_PKG: {
        aip_msg_pkg_t m;
        if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
        if (!aip_access_check(&ctp->info, AIP_PERM_LIFECYCLE)) {
            aip_core_count_denial(g_core);
            m.result = SCOREAI_EDENIED;
        } else {
            m.result = aip_core_pkg(g_core, &m);
        }
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    case AIP_C_PKG_LIST: {
        aip_msg_pkg_list_t m;
        if (!read_req(ctp, &m, sizeof(m))) return EINVAL;
        m.result = aip_core_pkg_list(g_core, &m);
        reply_devctl(ctp->rcvid, &m, sizeof(m), NULL, 0);
        return _RESMGR_NOREPLY;
    }
    default:
        return ENOSYS;
    }
}

static int qnx_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb)
{
    int status = iofunc_devctl_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT) return status;
    int cmd = cmd_of(msg->i.dcmd);
    if (cmd < 0) return ENOSYS;
    /* who sent it: the kernel trace then shows that client thread's
     * SEND/REPLY-blocked and READY states around this request */
    aip_platform_trace(AIP_TR_RECV, (uint32_t)ctp->info.pid, (uint32_t)ctp->info.tid);
    ocb_ent_t *e = ent_get(ctp, ocb);
    if (!e) return ENOMEM;
    /* Every client of /dev/score/aip shares one attribute structure, which
     * the resmgr layer locks around each handler. Inference must not run
     * under it, or one slow request would serialise all clients. */
    iofunc_attr_unlock(&g_attr);      /* ocb->attr == &g_attr: one device */
    status = handle(ctp, e, cmd);
    iofunc_attr_lock(&g_attr);
    ent_put(e);
    return status;
}

/* ---- deadlines: the kernel unblock pulse ----------------------------- */
/* A client's TimerTimeout() fired while it was reply-blocked on us. The
 * client stays blocked until we reply, so stop the job and let its own
 * thread reply (ETIMEOUT, or a partial result). */
static int qnx_unblock(resmgr_context_t *ctp, io_pulse_t *msg, RESMGR_OCB_T *ocb)
{
    struct _msg_info info;
    (void)msg;
    (void)ocb;
    if (MsgInfo(ctp->rcvid, &info) == -1 || !(info.flags & _NTO_MI_UNBLOCK_REQ))
        return _RESMGR_NOREPLY;                    /* already answered */
    int stopped = aip_core_cancel(g_core, (uint64_t)ctp->rcvid, AIP_STOP_DEADLINE);
    aip_platform_trace(AIP_TR_UNBLOCK, (uint32_t)ctp->rcvid, stopped ? 1u : 0u);
    if (stopped && aip_verbose) aip_log("unblock rcvid %ld: job stopped", (long)ctp->rcvid);
    /* Not found: the request is still between MsgReceive and submit, or is
     * not an invoke. Its handler replies soon; the core also sees the passed
     * deadline at its first check. Never reply here (see rule 1 above). */
    return _RESMGR_NOREPLY;
}

/* ---- /dev/score/status: state as a text file ---------------------- */
/* Reads on one attribute are serialised by the resmgr layer's attribute
 * lock, so one snapshot buffer is enough. A read at offset 0 takes a fresh
 * snapshot; later reads of the same open continue in it. */
static iofunc_attr_t g_status_attr;
static char g_snap[12288];
static size_t g_snap_len;
static const void *g_snap_ocb;

static const char *const k_states[] = { "?", "registered", "verified", "active", "inactive" };

static size_t snap_printf(size_t o, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static size_t snap_printf(size_t o, const char *fmt, ...)
{
    if (o >= sizeof(g_snap)) return o;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(g_snap + o, sizeof(g_snap) - o, fmt, ap);
    va_end(ap);
    if (n < 0) return o;
    o += (size_t)n;
    return o < sizeof(g_snap) ? o : sizeof(g_snap) - 1;
}

static size_t render_status(void)
{
    aip_msg_status_t st;
    aip_core_status(g_core, &st);
    size_t o = 0;
    char sup[48] = "";
    if (st.supervised)
        snprintf(sup, sizeof(sup), ", supervised (%u restart%s)", st.restarts, st.restarts == 1 ? "" : "s");
    o = snap_printf(o, "score-aip %s on %s, pid %d, up %.1f s, protocol v%u%s\n", st.version, st.os,
                    (int)st.server_pid, (double)st.uptime_ns / 1e9, st.proto_version, sup);
    o = snap_printf(o, "runtimes:   %s\nQM workers: %u, %s\naccess:     %s%s\n", st.backends, st.qm_workers,
                    st.qm_sched, g_access, st.dev_mode ? "; developer mode ON" : "");
    o = snap_printf(o, "safety:     %s\n", st.safety_gate);
    o = snap_printf(o, "requests %llu: ok %llu, partial %llu, timeout %llu, cancelled %llu, denied %llu, errors %llu\n",
                    (unsigned long long)st.invokes, (unsigned long long)st.ok, (unsigned long long)st.partials,
                    (unsigned long long)st.timeouts, (unsigned long long)st.cancels,
                    (unsigned long long)st.denials, (unsigned long long)st.errors);
    o = snap_printf(o, "lockdown:   %u abilities denied and locked after start-up\n", st.abilities_locked);
    o = snap_printf(o, "code:       %s\n", g_nocode ? "no new code after start-up (-X: prot_exec and "
                    "prot_write_and_exec denied and locked)" : "new code can still be mapped (-X forbids it)");
    char hb[128];
    aip_hb_desc(hb, sizeof(hb));
    o = snap_printf(o, "heartbeat:  %s\n", hb);
    char adm[160];
    aip_core_last_admission(g_core, adm, sizeof(adm));
    o = snap_printf(o, "admission:  %s\n", adm[0] ? adm : "none yet (budget_us in the deployment config)");
    char sh[512];
    if (aip_core_shadow_text(g_core, sh, sizeof(sh)) > 0) {
        for (char *line = sh, *nl; *line; line = nl + 1) {     /* one line per shadow */
            nl = strchr(line, '\n');
            if (!nl) break;
            *nl = '\0';
            o = snap_printf(o, "shadow:     %s\n", line);
        }
    }
    o = snap_printf(o, "connections %u, sessions %u, models %u, QM queue %u\n", st.connections, st.sessions,
                    st.models_loaded, st.qm_queue_depth);
    if (st.last_crash[0]) o = snap_printf(o, "last crash: %s\n", st.last_crash);
    o = snap_printf(o, "\n");
    o = snap_printf(o, "%-14s %-9s %-7s %5s %9s %8s %8s %9s %9s %9s %8s %5s %5s\n", "MODEL", "VERSION", "DOMAIN",
                    "SESS", "REQUESTS", "TIMEOUT", "PARTIAL", "P50 ms", "P99 ms", "MAX ms", "CPU s", "PRIO", "FROM");
    aip_msg_model_stats_t ms;
    for (uint32_t i = 0;; i++) {
        memset(&ms, 0, sizeof(ms));
        ms.index = i;
        if (aip_core_model_stats(g_core, &ms) != SCOREAI_EOK || i >= ms.count) break;
        char pr[12] = "-", fr[12] = "-";
        if (ms.last_prio >= 0) {
            snprintf(pr, sizeof(pr), "%d", ms.last_prio);
            snprintf(fr, sizeof(fr), "%d", ms.last_client_prio);
        }
        o = snap_printf(o, "%-14.14s %-9.9s %-7s %5u %9llu %8llu %8llu %9.3f %9.3f %9.3f %8.2f %5s %5s\n", ms.name,
                        ms.version, ms.domain == AIP_DOMAIN_SAFETY ? "safety" : "qm", ms.sessions,
                        (unsigned long long)ms.invokes, (unsigned long long)ms.timeouts,
                        (unsigned long long)ms.partials, (double)ms.p50_ns / 1e6, (double)ms.p99_ns / 1e6,
                        (double)ms.max_ns / 1e6, (double)ms.cpu_ns / 1e9, pr, fr);
        if (ms.monitored)
            o = snap_printf(o, "  domain monitor (%s): checked %llu, outside bounds %llu, novel %llu, refused %llu%s%s\n",
                            ms.mon_enforce ? "enforced" : "flags", (unsigned long long)ms.mon_checked,
                            (unsigned long long)ms.mon_bounds, (unsigned long long)ms.mon_novel,
                            (unsigned long long)ms.mon_refused, ms.mon_last[0] ? "; latest: " : "", ms.mon_last);
    }
    o = snap_printf(o, "PRIO: priority the last request ran at inside the service. FROM: its client's priority.\n"
                       "Safety requests run in the receiving thread, so PRIO = FROM (message-driven priority\n"
                       "inheritance). QM requests run on sporadic workers at their own priority.\n");
    o = snap_printf(o, "\n%-14s %-9s %-10s %-4s %s\n", "PACKAGE", "VERSION", "STATE", "LKG", "KEY");
    aip_msg_pkg_list_t pl;
    for (uint32_t i = 0;; i++) {
        memset(&pl, 0, sizeof(pl));
        pl.index = i;
        if (aip_core_pkg_list(g_core, &pl) != SCOREAI_EOK || i >= pl.count) break;
        o = snap_printf(o, "%-14.14s %-9.9s %-10s %-4s %s\n", pl.name, pl.version,
                        pl.state < 5 ? k_states[pl.state] : "?", pl.lkg ? "yes" : "", pl.key_id);
    }
    return o;
}

static int status_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb)
{
    iofunc_ocb_t *io = (iofunc_ocb_t *)ocb;
    int st = iofunc_read_verify(ctp, msg, io, NULL);
    if (st != EOK) return st;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) return ENOSYS;
    if (io->offset == 0 || g_snap_ocb != (const void *)ocb) {
        trace_identity();
        g_snap_len = render_status();
        g_snap_ocb = ocb;
    }
    size_t off = io->offset > 0 ? (size_t)io->offset : 0;
    size_t want = (size_t)_IO_READ_GET_NBYTES(msg);
    size_t nb = off < g_snap_len ? g_snap_len - off : 0;
    if (nb > want) nb = want;
    MsgReply(ctp->rcvid, (long)nb, g_snap + off, nb);    /* status = bytes read */
    io->offset += (off_t)nb;
    return _RESMGR_NOREPLY;
}

#ifdef AIP_HAVE_SLOG2
static slog2_buffer_t g_slog;

static void slog_sink(const char *line)
{
    slog2f(g_slog, 0, SLOG2_INFO, "%s", line);
}

static void slog_init(void)
{
    slog2_buffer_set_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.num_buffers = 1;
    cfg.buffer_set_name = "score-aip";
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "service";
    cfg.buffer_config[0].num_pages = 8;
    if (slog2_register(&cfg, &g_slog, 0) == 0) aip_log_sink = slog_sink;
}
#endif

/* ---- main ------------------------------------------------------------ */

static void on_signal(int s)
{
    static const char m[] = "score-aip: shutting down\n";
    (void)s;
    (void)!write(2, m, sizeof(m) - 1);
    /* An orderly stop (slay, SIGTERM): mark the black box clean so the next
     * instance reports no crash. Async-signal-safe: one store into the
     * shared ring through a global pointer, no lock, no allocation. */
    aip_bb_close();
    _exit(0);
}

static void parse_qm(char *s, aip_qm_sched_t *q)
{
    for (char *c = s; *c; c++)
        if (*c == ',') *c = ' ';
    q->workers = (int)aip_param_long(s, "workers", q->workers);
    q->hi_prio = (int)aip_param_long(s, "hi", q->hi_prio);
    q->lo_prio = (int)aip_param_long(s, "lo", q->lo_prio);
    q->budget_us = (int)aip_param_long(s, "budget_ms", q->budget_us / 1000) * 1000;
    q->period_us = (int)aip_param_long(s, "period_ms", q->period_us / 1000) * 1000;
    long cpu = aip_param_long(s, "cpu", -1);            /* cpu=N: pin the QM workers to CPU N */
    if (cpu >= 0 && cpu < 64) q->cpus = 1ull << cpu;
}

static void usage(const char *p)
{
    fprintf(stderr,
            "usage: %s [-p path] [-S store] [-K trust_dir] [-c deploy.conf] [-D] [-s] [-X]\n"
            "          [-Q workers=N,hi=P,lo=P,budget_ms=B,period_ms=T,cpu=C] [-t threads] [-v] [-W]\n"
            "  -p  device path (default " AIP_DEVICE_PATH ")\n"
            "  -W  supervise: run the service as a child and restart it if it dies\n"
            "  -D  developer mode: allow unsigned raw-path loads (admin permission)\n"
            "  -s  strict: require a loaded security policy (deny all without one)\n"
            "  -X  no new code once serving: after the lockdown, also deny and lock prot_exec and\n"
            "      prot_write_and_exec (no library loads, no executable memory); exits if refused\n"
            "  -Q  QM workers: SCHED_SPORADIC at hi for budget_ms per period_ms, then lo;\n"
            "      cpu=C confines them to CPU C (a ThreadCtl runmask)\n"
            "environment:\n"
            "  SCOREAI_HANG_MS=500         -W: kill a service whose heartbeat is this old (0: off)\n"
            "  SCOREAI_START_MS=10000      -W: kill a service that has not come up in this long (0: off)\n"
            "  SCOREAI_POSTMORTEM_DIR=/tmp where the next instance writes a crashed one's black box report\n"
            "  SCOREAI_ORT_LIB=path      the ONNX Runtime library (default libonnxruntime.so.1 or .so on the\n"
            "                            loader path); without one, ONNX packages are refused\n"
            "  SECPOL_scoreai_<perm>_GID   without a loaded policy, libsecpol lets only this group <perm>\n", p);
}

/* ---- give up what start-up needed ----------------------------------- */
/* Once the paths are attached and the workers run, the service never again
 * spawns, forks, maps physical memory, touches I/O ports or interrupts,
 * adds to the path space, changes its identity or creates abilities. Deny
 * all of that for root and non-root and lock it: even a compromised service
 * running as root cannot take any of it back. Returns how many it locked. */
static unsigned lockdown(void)
{
#define LD (PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK)
    int rc = procmgr_ability(0,
        LD | PROCMGR_AID_SPAWN, LD | PROCMGR_AID_FORK, LD | PROCMGR_AID_SPAWN_SETUID,
        LD | PROCMGR_AID_SPAWN_SETGID, LD | PROCMGR_AID_SETUID, LD | PROCMGR_AID_SETGID,
        LD | PROCMGR_AID_SETTYPEID, LD | PROCMGR_AID_CHILD_NEWAPP, LD | PROCMGR_AID_MEM_PHYS,
        LD | PROCMGR_AID_MEM_ADD, LD | PROCMGR_AID_MEM_SPECIAL, LD | PROCMGR_AID_IO,
        LD | PROCMGR_AID_INTERRUPT, LD | PROCMGR_AID_PATHSPACE, LD | PROCMGR_AID_ABLE_CREATE,
        LD | PROCMGR_AID_ABLE_PRIV, LD | PROCMGR_AID_XPROCESS_ABLE, LD | PROCMGR_AID_XPROCESS_DEBUG,
        LD | PROCMGR_AID_XPROCESS_MEM_READ, LD | PROCMGR_AID_REBOOT, LD | PROCMGR_AID_CLOCKSET,
        LD | PROCMGR_AID_CONFSET, LD | PROCMGR_AID_MAC_POLICY, LD | PROCMGR_AID_MOUNTIFS,
        LD | PROCMGR_AID_PATH_TRUST, LD | PROCMGR_AID_CHROOT, LD | PROCMGR_AID_RLIMIT,
        LD | PROCMGR_AID_PRIVREG, LD | PROCMGR_AID_SWAP, LD | PROCMGR_AID_RSRCDBMGR,
        PROCMGR_AID_EOL);
#undef LD
    if (rc != EOK) {
        aip_log("lockdown: procmgr_ability: %s (the service keeps its start-up abilities)", strerror(rc));
        return 0;
    }
    aip_log("lockdown: 30 abilities denied and locked (spawn, fork, phys mem, I/O, interrupts, "
            "path space, setuid, able_create...)");
    return 30;
}

int main(int argc, char **argv)
{
    const char *path = AIP_DEVICE_PATH;
    aip_core_config_t cfg = { 0 };
    char qmspec[128];
    int opt, strict = 0, max_threads = 16;

    cfg.store_dir = "/data/scoreai/store";
    cfg.trust_dir = "/data/scoreai/trust";
    cfg.max_sessions_per_conn = 8;
    cfg.qm = (aip_qm_sched_t){ .workers = 1, .hi_prio = 10, .lo_prio = 2,
                               .budget_us = 20000, .period_us = 100000 };
    int supervise = 0;
    while ((opt = getopt(argc, argv, "p:S:K:c:DsQ:t:vVWXh")) != -1) {
        switch (opt) {
        case 'p': path = optarg; break;
        case 'S': cfg.store_dir = optarg; break;
        case 'K': cfg.trust_dir = optarg; break;
        case 'c': cfg.deploy_conf = optarg; break;
        case 'D': cfg.dev_mode = 1; break;
        case 's': strict = 1; break;
        case 'X': g_nocode = 1; break;
        case 'Q':
            aip_strlcpy(qmspec, optarg, sizeof(qmspec));
            parse_qm(qmspec, &cfg.qm);
            g_qm_cpus = cfg.qm.cpus;
            break;
        case 't': max_threads = atoi(optarg) < 2 ? 2 : atoi(optarg); break;
        case 'v': aip_verbose = 1; break;
        case 'V': printf("score-aip %s (qnx, protocol %u)\n", SCOREAI_VERSION_STRING, AIP_PROTO_VERSION); return 0;
        case 'W': supervise = 1; break;
        default: usage(argv[0]); return opt == 'h' ? 0 : 2;
        }
    }
    if (supervise) return aip_supervise(argc, argv);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGPIPE, SIG_IGN);
#ifdef AIP_HAVE_SLOG2
    slog_init();
#endif

    aip_access_init(strict, g_access, sizeof(g_access));
    cfg.endpoint = path;
    g_core = aip_core_create(&cfg);
    if (!g_core) { aip_log("cannot start the core"); return 1; }
    char gate[64];
    safety_gate_init(gate, sizeof(gate));

    dispatch_t *dpp = dispatch_create();
    if (!dpp) { aip_log("dispatch_create: %s", strerror(errno)); return 1; }

    resmgr_attr_t rattr;
    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max = 4;
    rattr.msg_max_size = 4096;      /* larger requests are read with resmgr_msgread() */

    resmgr_connect_funcs_t cfuncs;
    resmgr_io_funcs_t iofuncs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cfuncs, _RESMGR_IO_NFUNCS, &iofuncs);
    iofuncs.devctl = qnx_devctl;
    iofuncs.unblock = qnx_unblock;
    iofuncs.close_ocb = qnx_close_ocb;
    iofunc_attr_init(&g_attr, S_IFCHR | 0666, NULL, NULL);

    (void)mkdir("/dev/score", 0755);   /* harmless if refused; v0.1 did this on the same image */
    if (resmgr_attach(dpp, &rattr, path, _FTYPE_ANY, 0, &cfuncs, &iofuncs, &g_attr) == -1) {
        aip_log("resmgr_attach %s: %s", path, strerror(errno));
        return 1;
    }
    /* Beat only once the path is attached: to the -W supervisor a service
     * that has beaten is past its start-up (see core/aip_supervise.c). */
    if (aip_hb_start(g_core) > 0) aip_log("heartbeat: alive supervision by the -W supervisor");
    /* the status file: /dev/score/status next to the default device,
     * <path>.status next to any other (a second instance must not clash) */
    char spath[AIP_PATH_MAX + 16];
    if (strcmp(path, AIP_DEVICE_PATH) == 0) snprintf(spath, sizeof(spath), "/dev/score/status");
    else snprintf(spath, sizeof(spath), "%s.status", path);
    resmgr_connect_funcs_t scfuncs;
    resmgr_io_funcs_t siofuncs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &scfuncs, _RESMGR_IO_NFUNCS, &siofuncs);
    siofuncs.read = status_read;
    siofuncs.read64 = status_read;
    iofunc_attr_init(&g_status_attr, S_IFREG | 0444, NULL, NULL);
    if (resmgr_attach(dpp, &rattr, spath, _FTYPE_ANY, 0, &scfuncs, &siofuncs, &g_status_attr) == -1)
        aip_log("status file %s not attached: %s", spath, strerror(errno));

    /* Listing the runtimes asks each for its version, and a runtime that
     * opens a library (ONNX Runtime) does it now, with start-up abilities. */
    char be[160];
    aip_backend_list(be, sizeof(be));

    /* Everything that needed privilege is done: paths attached, workers
     * running, the safety ability created, libraries opened. Give the rest
     * up for good. */
    g_locked = lockdown();
    if (g_nocode) {
        int e = aip_nocode_lock();
        if (e) {
            aip_log("-X: no new code after start-up could not be put in force (%s); not serving without it",
                    strerror(-e));
            return 1;
        }
        g_locked += 2;
        aip_log("no new code after start-up (-X): %s", aip_nocode_desc());
    }

    aip_log("score-aip %s listening on %s (status: %s; runtimes: %s; QM: %s; access: %s%s)",
            SCOREAI_VERSION_STRING, path, spath, be, aip_core_qm_desc(g_core), g_access,
            cfg.dev_mode ? "; developer mode" : "");

    /* Several receiving threads: one can be busy inside a safety inference
     * (at its client's priority) while another takes the unblock pulse that
     * stops it, and others keep serving new clients. */
    thread_pool_attr_t pattr;
    memset(&pattr, 0, sizeof(pattr));
    pattr.handle = dpp;
    pattr.context_alloc = (__typeof__(pattr.context_alloc))dispatch_context_alloc;
    pattr.context_free = (__typeof__(pattr.context_free))dispatch_context_free;
    pattr.block_func = (__typeof__(pattr.block_func))dispatch_block;
    pattr.unblock_func = (__typeof__(pattr.unblock_func))dispatch_unblock;
    pattr.handler_func = (__typeof__(pattr.handler_func))dispatch_handler;
    pattr.lo_water = 2;
    pattr.hi_water = 4;
    pattr.increment = 1;
    pattr.maximum = (unsigned short)max_threads;
    aip_core_set_security(g_core, gate, g_locked);
    thread_pool_t *tpp = thread_pool_create(&pattr, POOL_FLAG_EXIT_SELF);
    if (!tpp) { aip_log("thread_pool_create: %s", strerror(errno)); return 1; }
    thread_pool_start(tpp);         /* does not return with POOL_FLAG_EXIT_SELF */
    return 0;
}
