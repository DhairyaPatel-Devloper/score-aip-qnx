/*
 * aip_server_linux.c - Linux transport of the score-aip service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * S-CORE feat_req__ai_platform__qnx_linux_support: every QNX feature must
 * also run on Linux. This transport serves the same protocol over a
 * SOCK_SEQPACKET UNIX socket so the core can be tested in CI:
 *   - identity from SO_PEERCRED;
 *   - large inputs as sealed memfds passed with SCM_RIGHTS (the service
 *     refuses a buffer that is not sealed against writes and resizing);
 *   - a deadline arrives as a CANCEL frame from the client library, which
 *     plays the role of QNX's kernel unblock pulse.
 * Each connection has a reader thread (so a CANCEL is seen while a job runs)
 * and an executor thread for safety-domain jobs.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include "aip_core.h"
#include "aip_heartbeat.h"
#include "aip_nocode.h"
#include "aip_util.h"
#include "aip_blackbox.h"
#include "scoreai.h"

typedef struct lconn lconn_t;

typedef struct ljob {
    aip_job_t   job;               /* must be first */
    lconn_t    *lc;
    uint32_t    request_id;
    aip_msg_invoke_t hdr;
    void       *map;               /* shm mapping */
    size_t      map_len;
    struct ljob *next;             /* executor queue */
    uint8_t     data[];            /* inline input, then output */
} ljob_t;

struct lconn {
    int             fd;
    uint32_t        seq;
    aip_conn_t     *conn;
    aip_client_id_t id;
    pthread_mutex_t mtx;           /* write lock + executor queue */
    pthread_cond_t  cv;
    ljob_t         *qhead, *qtail;
    int             stop;
    int             refs;          /* reader + executor + outstanding jobs */
    pthread_t       executor;      /* joined by the reader before its last unref */
};

static aip_core_t *g_core;
static uid_t g_uid;
static int g_strict;
/* Set by the signal handler, read by every reader thread: a lock-free
 * atomic is both async-signal-safe and race-free across threads. */
static atomic_int g_quit;
static unsigned g_seq;

/* ---- access control: same rules as QNX's secpol fallback --------- */
/* Env SECPOL_scoreai_<perm>_GID, then SECPOL_scoreai_GID, then SECPOL_GID:
 * the client's group must match. If none is set: root or the service's own
 * user (QNX would require root; Linux is relaxed for development). */
static int allowed(const lconn_t *lc, const char *perm)
{
    char var[64];
    const char *v;
    snprintf(var, sizeof(var), "SECPOL_scoreai_%s_GID", perm);
    if (!(v = getenv(var)) && !(v = getenv("SECPOL_scoreai_GID")) && !(v = getenv("SECPOL_GID"))) {
        if (g_strict) return lc->id.uid == 0;
        return lc->id.uid == 0 || lc->id.uid == g_uid;
    }
    return (gid_t)strtoul(v, NULL, 10) == lc->id.gid;
}

/* What `scoreai status` reports as the access control in force. */
static void access_desc(char *out, size_t len)
{
    static const char *const perms[] = { "load", "invoke", "lifecycle", "admin" };
    int rules = getenv("SECPOL_scoreai_GID") || getenv("SECPOL_GID");
    for (size_t i = 0; !rules && i < sizeof(perms) / sizeof(perms[0]); i++) {
        char var[64];
        snprintf(var, sizeof(var), "SECPOL_scoreai_%s_GID", perms[i]);
        rules = getenv(var) != NULL;
    }
    if (rules) snprintf(out, len, "group rules (SECPOL_scoreai_*_GID, like QNX secpol)");
    else if (g_strict) snprintf(out, len, "root only (-s)");
    else snprintf(out, len, "root or uid %u (Linux development default)", (unsigned)g_uid);
}

/* The safety lane: who may open a session on a safety-domain model. QNX
 * checks a custom ability (scoreai/safety) the kernel keeps per process.
 * Linux has no such thing: SECPOL_scoreai_safety_GID names the group a
 * client needs on top of the load permission; unset, load alone decides. */
static int safety_allowed(const lconn_t *lc)
{
    const char *v = getenv("SECPOL_scoreai_safety_GID");
    return !v || (gid_t)strtoul(v, NULL, 10) == lc->id.gid;
}

static void safety_desc(char *out, size_t len)
{
    const char *v = getenv("SECPOL_scoreai_safety_GID");
    if (v) snprintf(out, len, "group %s only (SECPOL_scoreai_safety_GID)", v);
    else snprintf(out, len, "same rule as load (Linux; QNX checks an ability)");
}

/* ---- framing ------------------------------------------------------ */

static void lc_unref(lconn_t *lc)
{
    pthread_mutex_lock(&lc->mtx);
    int last = --lc->refs == 0;
    pthread_mutex_unlock(&lc->mtx);
    if (!last) return;
    close(lc->fd);
    pthread_mutex_destroy(&lc->mtx);
    pthread_cond_destroy(&lc->cv);
    free(lc);
}

static void send_reply(lconn_t *lc, uint32_t cmd, uint32_t req, int32_t status,
                       const void *a, size_t alen, const void *b, size_t blen)
{
    aip_frame_t f = { cmd, req, (uint32_t)(alen + blen), status };
    struct iovec iov[3] = { { &f, sizeof(f) }, { (void *)a, alen }, { (void *)b, blen } };
    struct msghdr mh = { 0 };
    mh.msg_iov = iov;
    mh.msg_iovlen = blen ? 3 : (alen ? 2 : 1);
    pthread_mutex_lock(&lc->mtx);
    ssize_t w = sendmsg(lc->fd, &mh, MSG_NOSIGNAL);
    pthread_mutex_unlock(&lc->mtx);
    (void)w;                       /* a client that left gets nothing; fine */
}

static void ljob_free(ljob_t *lj)
{
    if (lj->map) munmap(lj->map, lj->map_len);
    free(lj);
}

static void reply_invoke(ljob_t *lj)
{
    aip_job_t *j = &lj->job;
    lj->hdr.result = j->result;
    lj->hdr.output_len = j->out_len;
    lj->hdr.latency_ns = j->latency_ns;
    lj->hdr.cpu_ns = j->cpu_ns;
    lj->hdr.served_prio = j->served_prio;
    lj->hdr.mon_flags = j->mon_flags;
    lj->hdr.mon_novelty = j->mon_novelty;
    memcpy(lj->hdr.mon_detail, j->mon_detail, sizeof(lj->hdr.mon_detail));
    lj->hdr.queue_ns = j->queue_ns;
    lj->hdr.progress = j->progress;
    lj->hdr.domain = j->domain;
    send_reply(lj->lc, AIP_C_INVOKE, lj->request_id, 0, &lj->hdr, sizeof(lj->hdr),
               j->out, j->out_len);
}

static void qm_complete(aip_job_t *j)       /* from a QM worker or a canceller */
{
    ljob_t *lj = (ljob_t *)j;
    lconn_t *lc = lj->lc;
    reply_invoke(lj);
    ljob_free(lj);
    lc_unref(lc);
}

static void *executor(void *arg)
{
    lconn_t *lc = arg;
    for (;;) {
        pthread_mutex_lock(&lc->mtx);
        while (!lc->stop && !lc->qhead) pthread_cond_wait(&lc->cv, &lc->mtx);
        ljob_t *lj = lc->qhead;
        if (lj) {
            lc->qhead = lj->next;
            if (!lc->qhead) lc->qtail = NULL;
        }
        int stop = lc->stop && !lj;
        pthread_mutex_unlock(&lc->mtx);
        if (stop) break;
        if (!lj) continue;
        if (aip_core_submit(g_core, &lj->job) == AIP_SUBMIT_DONE) {
            reply_invoke(lj);
            ljob_free(lj);
            lc_unref(lc);
        }                                   /* QUEUED: qm_complete replies */
    }
    lc_unref(lc);
    return NULL;
}

/* ---- request handling --------------------------------------------- */

static int map_sealed(int fd, size_t len, void **map)
{
    int seals = fcntl(fd, F_GET_SEALS);
    int need = F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    if (seals < 0 || (seals & need) != need) return SCOREAI_EINVAL;   /* must be immutable */
    struct stat st;
    if (fstat(fd, &st) != 0 || (uint64_t)st.st_size < len) return SCOREAI_EINVAL;
    void *p = mmap(NULL, len, PROT_READ, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) return SCOREAI_EINTERNAL;
    *map = p;
    return SCOREAI_EOK;
}

static void handle_invoke(lconn_t *lc, const aip_frame_t *f, uint8_t *payload, int rx_fd)
{
    aip_msg_invoke_t h;
    if (f->len < sizeof(h)) { send_reply(lc, f->cmd, f->request_id, EINVAL, NULL, 0, NULL, 0); return; }
    memcpy(&h, payload, sizeof(h));
    int shm = (h.flags & AIP_INV_INPUT_SHM) != 0;
    uint32_t inl = shm ? 0 : h.input_len;
    uint32_t cap = h.output_cap > AIP_INLINE_MAX ? AIP_INLINE_MAX : h.output_cap;
    int bad = (!shm && (h.input_len > AIP_INLINE_MAX || f->len != sizeof(h) + h.input_len)) ||
              (shm && (rx_fd < 0 || h.input_len == 0 || h.input_len > AIP_SHM_MAX));
    if (!allowed(lc, "invoke")) {
        aip_core_count_denial(g_core);
        h.result = SCOREAI_EDENIED;
        h.output_len = 0;
        send_reply(lc, f->cmd, f->request_id, 0, &h, sizeof(h), NULL, 0);
        return;
    }
    if (bad) {
        h.result = SCOREAI_EINVAL;
        h.output_len = 0;
        send_reply(lc, f->cmd, f->request_id, 0, &h, sizeof(h), NULL, 0);
        return;
    }
    ljob_t *lj = calloc(1, sizeof(*lj) + inl + cap);
    if (!lj) { send_reply(lc, f->cmd, f->request_id, ENOMEM, NULL, 0, NULL, 0); return; }
    lj->lc = lc;
    lj->request_id = f->request_id;
    lj->hdr = h;
    aip_job_t *j = &lj->job;
    if (shm) {
        int r = map_sealed(rx_fd, h.input_len, &lj->map);
        if (r != SCOREAI_EOK) {
            h.result = r;
            h.output_len = 0;
            send_reply(lc, f->cmd, f->request_id, 0, &h, sizeof(h), NULL, 0);
            free(lj);
            return;
        }
        lj->map_len = h.input_len;
        j->in = lj->map;
    } else {
        memcpy(lj->data, payload + sizeof(h), inl);
        j->in = lj->data;
    }
    j->in_len = h.input_len;
    j->out = lj->data + inl;
    j->out_cap = cap;
    j->conn = lc->conn;
    j->key = ((uint64_t)lc->seq << 32) | f->request_id;
    j->session_id = h.session_id;
    j->flags = h.flags;
    j->deadline_ns = h.deadline_ns;
    j->client_prio = 0;
    j->complete = qm_complete;
    j->tctx = lc;
    pthread_mutex_lock(&lc->mtx);
    lc->refs++;                       /* released when the reply is sent */
    if (lc->qtail) lc->qtail->next = lj; else lc->qhead = lj;
    lc->qtail = lj;
    pthread_cond_signal(&lc->cv);
    pthread_mutex_unlock(&lc->mtx);
}

static void handle(lconn_t *lc, const aip_frame_t *f, uint8_t *p, int rx_fd)
{
    switch (f->cmd) {
    case AIP_C_INVOKE:
        handle_invoke(lc, f, p, rx_fd);
        return;
    case AIP_C_HELLO: {
        aip_msg_hello_t h;
        if (f->len != sizeof(h)) break;
        memcpy(&h, p, sizeof(h));
        aip_core_hello(g_core, &h, &lc->id);
        send_reply(lc, f->cmd, f->request_id, 0, &h, sizeof(h), NULL, 0);
        return;
    }
    case AIP_C_STATUS: {
        aip_msg_status_t st;
        aip_core_status(g_core, &st);
        access_desc(st.access, sizeof(st.access));
        send_reply(lc, f->cmd, f->request_id, 0, &st, sizeof(st), NULL, 0);
        return;
    }
    case AIP_C_LOAD: {
        aip_msg_load_t m;
        if (f->len != sizeof(m)) break;
        memcpy(&m, p, sizeof(m));
        if (!allowed(lc, "load") || ((m.flags & AIP_LOAD_DEV) && !allowed(lc, "admin"))) {
            aip_core_count_denial(g_core);
            m.result = SCOREAI_EDENIED;
        } else if (aip_core_domain_of(g_core, &m) == AIP_DOMAIN_SAFETY && !safety_allowed(lc)) {
            char name[AIP_NAME_MAX];
            aip_field(name, sizeof(name), m.name, sizeof(m.name));
            aip_log("safety gate: pid %d (uid %u, gid %u) may not open safety model %s",
                    (int)lc->id.pid, (unsigned)lc->id.uid, (unsigned)lc->id.gid, name);
            aip_bb_record(AIP_BB_DENY, (int32_t)lc->id.pid, 0, AIP_DOMAIN_SAFETY, name, SCOREAI_EDENIED, 0, 0);
            aip_core_count_denial(g_core);
            m.result = SCOREAI_EDENIED;
        } else {
            m.result = aip_core_load(g_core, lc->conn, &m);
        }
        send_reply(lc, f->cmd, f->request_id, 0, &m, sizeof(m), NULL, 0);
        return;
    }
    case AIP_C_UNLOAD: {
        aip_msg_unload_t m;
        if (f->len != sizeof(m)) break;
        memcpy(&m, p, sizeof(m));
        m.result = aip_core_unload(g_core, lc->conn, m.session_id);
        send_reply(lc, f->cmd, f->request_id, 0, &m, sizeof(m), NULL, 0);
        return;
    }
    case AIP_C_CANCEL: {
        aip_msg_cancel_t m;
        if (f->len != sizeof(m)) break;
        memcpy(&m, p, sizeof(m));
        if (m.request_id) {              /* client deadline: like a QNX unblock pulse */
            aip_core_cancel(g_core, ((uint64_t)lc->seq << 32) | m.request_id, AIP_STOP_DEADLINE);
            return;                      /* the INVOKE reply is the answer */
        }
        m.result = aip_core_cancel_session(g_core, lc->conn, m.session_id);
        send_reply(lc, f->cmd, f->request_id, 0, &m, sizeof(m), NULL, 0);
        return;
    }
    case AIP_C_MODEL_STATS: {
        aip_msg_model_stats_t m;
        if (f->len != sizeof(m)) break;
        memcpy(&m, p, sizeof(m));
        m.result = aip_core_model_stats(g_core, &m);
        send_reply(lc, f->cmd, f->request_id, 0, &m, sizeof(m), NULL, 0);
        return;
    }
    case AIP_C_PKG: {
        aip_msg_pkg_t m;
        if (f->len != sizeof(m)) break;
        memcpy(&m, p, sizeof(m));
        if (!allowed(lc, "lifecycle")) {
            aip_core_count_denial(g_core);
            m.result = SCOREAI_EDENIED;
        } else {
            m.result = aip_core_pkg(g_core, &m);
        }
        send_reply(lc, f->cmd, f->request_id, 0, &m, sizeof(m), NULL, 0);
        return;
    }
    case AIP_C_PKG_LIST: {
        aip_msg_pkg_list_t m;
        if (f->len != sizeof(m)) break;
        memcpy(&m, p, sizeof(m));
        m.result = aip_core_pkg_list(g_core, &m);
        send_reply(lc, f->cmd, f->request_id, 0, &m, sizeof(m), NULL, 0);
        return;
    }
    default:
        send_reply(lc, f->cmd, f->request_id, ENOSYS, NULL, 0, NULL, 0);
        return;
    }
    send_reply(lc, f->cmd, f->request_id, EINVAL, NULL, 0, NULL, 0);
}

static void *reader(void *arg)
{
    lconn_t *lc = arg;
    uint8_t *buf = malloc(AIP_FRAME_MAX);
    while (buf && !atomic_load_explicit(&g_quit, memory_order_relaxed)) {
        struct iovec iov = { buf, AIP_FRAME_MAX };
        union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr align; } cbuf;
        struct msghdr mh = { 0 };
        mh.msg_iov = &iov;
        mh.msg_iovlen = 1;
        mh.msg_control = cbuf.b;
        mh.msg_controllen = sizeof(cbuf.b);
        ssize_t n = recvmsg(lc->fd, &mh, MSG_CMSG_CLOEXEC);
        if (n <= 0) break;
        int rx_fd = -1;
        for (struct cmsghdr *c = CMSG_FIRSTHDR(&mh); c; c = CMSG_NXTHDR(&mh, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS)
                memcpy(&rx_fd, CMSG_DATA(c), sizeof(int));
        aip_frame_t f;
        if ((size_t)n < sizeof(f) || (mh.msg_flags & MSG_TRUNC)) {
            if (rx_fd >= 0) close(rx_fd);
            break;                                 /* malformed: drop the client */
        }
        memcpy(&f, buf, sizeof(f));
        if (f.len != (size_t)n - sizeof(f)) {
            if (rx_fd >= 0) close(rx_fd);
            break;
        }
        handle(lc, &f, buf + sizeof(f), rx_fd);
        if (rx_fd >= 0) close(rx_fd);              /* the mapping, if any, keeps it */
    }
    free(buf);
    /* Client gone. First take back the jobs the executor has not started
     * (they must not reach the core after the connection is closed), then
     * close the connection in the core, which cancels the running job. */
    pthread_mutex_lock(&lc->mtx);
    lc->stop = 1;
    ljob_t *pending = lc->qhead;
    lc->qhead = lc->qtail = NULL;
    pthread_cond_signal(&lc->cv);
    pthread_mutex_unlock(&lc->mtx);
    while (pending) {
        ljob_t *next = pending->next;
        pending->job.result = SCOREAI_ECANCEL;
        pending->job.out_len = 0;
        ljob_free(pending);
        lc_unref(lc);
        pending = next;
    }
    aip_conn_close(g_core, lc->conn);
    pthread_join(lc->executor, NULL);
    shutdown(lc->fd, SHUT_RDWR);
    lc_unref(lc);
    return NULL;
}

static void on_signal(int s) { (void)s; atomic_store_explicit(&g_quit, 1, memory_order_relaxed); }

static void usage(const char *p)
{
    fprintf(stderr,
            "usage: %s [-L socket] [-S store] [-K trust_dir] [-c deploy.conf] [-D] [-s] [-X]\n"
            "          [-Q workers=N,hi=P,lo=P,budget_ms=B,period_ms=T,cpu=C] [-v] [-W]\n"
            "  -D  developer mode: allow unsigned raw-path loads (admin permission)\n"
            "  -W  supervise: run the service as a child and restart it if it dies\n"
            "  -s  strict: without SECPOL_*_GID variables only root may call\n"
            "  -X  no new code once serving: no library loads, no executable memory, no exec\n"
            "      (a seccomp filter on every thread; the service exits if the kernel refuses)\n"
            "environment:\n"
            "  SCOREAI_HANG_MS=500         -W: kill a service whose heartbeat is this old (0: off)\n"
            "  SCOREAI_START_MS=10000      -W: kill a service that has not come up in this long (0: off)\n"
            "  SCOREAI_POSTMORTEM_DIR=/tmp where the next instance writes a crashed one's black box report\n"
            "  SCOREAI_ORT_LIB=path      the ONNX Runtime library (default libonnxruntime.so.1 or .so on the\n"
            "                            loader path); without one, ONNX packages are refused\n"
            "  SECPOL_scoreai_<perm>_GID   only this group may <perm>: load, invoke, lifecycle, admin, safety\n", p);
}

static void parse_qm(const char *s, aip_qm_sched_t *q)
{
    q->workers = (int)aip_param_long(s, "workers", q->workers);
    q->hi_prio = (int)aip_param_long(s, "hi", q->hi_prio);
    q->lo_prio = (int)aip_param_long(s, "lo", q->lo_prio);
    q->budget_us = (int)aip_param_long(s, "budget_ms", q->budget_us / 1000) * 1000;
    q->period_us = (int)aip_param_long(s, "period_ms", q->period_us / 1000) * 1000;
    long cpu = aip_param_long(s, "cpu", -1);            /* cpu=N: pin the QM workers to CPU N */
    if (cpu >= 0 && cpu < 64) q->cpus = 1ull << cpu;
}

int main(int argc, char **argv)
{
    const char *sock_env = getenv("SCOREAI_SOCKET");
    const char *sock = sock_env ? sock_env : "/tmp/scoreai.sock";
    aip_core_config_t cfg = { 0 };
    cfg.store_dir = "/tmp/scoreai/store";
    cfg.trust_dir = "/tmp/scoreai/trust";
    cfg.max_sessions_per_conn = 8;
    cfg.qm = (aip_qm_sched_t){ .workers = 1, .hi_prio = 10, .lo_prio = 2,
                               .budget_us = 20000, .period_us = 100000 };
    char qmspec[128];
    int opt, nocode = 0;
    int supervise = 0;
    while ((opt = getopt(argc, argv, "L:S:K:c:DsQ:vVWXh")) != -1) {
        switch (opt) {
        case 'L': sock = optarg; break;
        case 'S': cfg.store_dir = optarg; break;
        case 'K': cfg.trust_dir = optarg; break;
        case 'c': cfg.deploy_conf = optarg; break;
        case 'D': cfg.dev_mode = 1; break;
        case 's': g_strict = 1; break;
        case 'X': nocode = 1; break;
        case 'Q':
            aip_strlcpy(qmspec, optarg, sizeof(qmspec));
            for (char *c = qmspec; *c; c++)
                if (*c == ',') *c = ' ';
            parse_qm(qmspec, &cfg.qm);
            break;
        case 'v': aip_verbose = 1; break;
        case 'V': printf("score-aip %s (linux, protocol %u)\n", SCOREAI_VERSION_STRING, AIP_PROTO_VERSION); return 0;
        case 'W': supervise = 1; break;
        default: usage(argv[0]); return opt == 'h' ? 0 : 2;
        }
    }
    if (supervise) return aip_supervise(argc, argv);
    g_uid = getuid();
    signal(SIGPIPE, SIG_IGN);
    struct sigaction sa = { 0 };
    sa.sa_handler = on_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    cfg.endpoint = sock;
    g_core = aip_core_create(&cfg);
    if (!g_core) { aip_log("cannot start the core"); return 1; }
    char gate[64];
    safety_desc(gate, sizeof(gate));
    aip_core_set_security(g_core, gate, 0);

    int ls = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    if (ls < 0 || aip_strlcpy(addr.sun_path, sock, sizeof(addr.sun_path))) {
        aip_log("bad socket path %s", sock);
        return 1;
    }
    unlink(sock);
    if (bind(ls, (struct sockaddr *)&addr, sizeof(addr)) != 0 || listen(ls, 64) != 0) {
        aip_log("cannot listen on %s: %s", sock, strerror(errno));
        return 1;
    }
    chmod(sock, 0666);
    /* Beat only once clients can reach us: to the -W supervisor a service
     * that has beaten is past its start-up, so its death is a crash to
     * restart at once, not a start-up failure to slow down. */
    if (aip_hb_start(g_core) > 0) aip_log("heartbeat: alive supervision by the -W supervisor");
    char be[160];
    aip_backend_list(be, sizeof(be));
    aip_log("listening on %s (runtimes: %s; QM: %s%s)", sock, be, aip_core_qm_desc(g_core),
            cfg.dev_mode ? "; developer mode" : "");
    /* -X: everything that needed new code is done (runtimes listed, so
     * their libraries are open; threads started); forbid it from here on */
    if (nocode) {
        int e = aip_nocode_lock();
        if (e) {
            aip_log("-X: no new code after start-up could not be put in force (%s); not serving without it",
                    strerror(-e));
            return 1;
        }
        aip_log("no new code after start-up (-X): %s", aip_nocode_desc());
    }

    while (!atomic_load_explicit(&g_quit, memory_order_relaxed)) {
        struct pollfd pfd = { ls, POLLIN, 0 };
        if (poll(&pfd, 1, 200) <= 0) continue;
        int fd = accept4(ls, NULL, NULL, SOCK_CLOEXEC);
        if (fd < 0) continue;
        struct ucred cr;
        socklen_t cl = sizeof(cr);
        if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cr, &cl) != 0) { close(fd); continue; }
        lconn_t *lc = calloc(1, sizeof(*lc));
        if (!lc) { close(fd); continue; }
        lc->fd = fd;
        lc->seq = ++g_seq;
        lc->id = (aip_client_id_t){ cr.pid, cr.uid, cr.gid };
        lc->conn = aip_conn_open(g_core, &lc->id);
        lc->refs = 2;                               /* reader + executor */
        pthread_mutex_init(&lc->mtx, NULL);
        pthread_cond_init(&lc->cv, NULL);
        if (!lc->conn || pthread_create(&lc->executor, NULL, executor, lc) != 0) {
            if (lc->conn) aip_conn_close(g_core, lc->conn);   /* don't leak it in the core */
            pthread_mutex_destroy(&lc->mtx);
            pthread_cond_destroy(&lc->cv);
            close(fd);
            free(lc);
            continue;
        }
        /* The reader owns lc from the moment it starts and may free it at
         * once (a client that connects and leaves), so it is created
         * detached and lc is never touched here after a successful create. */
        pthread_t rt;
        pthread_attr_t ra;
        pthread_attr_init(&ra);
        pthread_attr_setdetachstate(&ra, PTHREAD_CREATE_DETACHED);
        int rc = pthread_create(&rt, &ra, reader, lc);
        pthread_attr_destroy(&ra);
        if (rc != 0) {
            aip_conn_close(g_core, lc->conn);
            pthread_mutex_lock(&lc->mtx);
            lc->stop = 1;
            pthread_cond_signal(&lc->cv);
            pthread_mutex_unlock(&lc->mtx);
            pthread_join(lc->executor, NULL);
            lc_unref(lc);
        }
    }
    aip_log("shutting down");
    aip_bb_close();             /* an orderly stop: the next instance has no crash to report */
    close(ls);
    unlink(sock);
    return 0;
}
