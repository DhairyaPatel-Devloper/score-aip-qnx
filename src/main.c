/*
 * main.c — score-aip-qnx resource manager entry point
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/resmgr.h>
#include <sys/neutrino.h>

#include "aip_resmgr.h"
#include "aip_model.h"
#include "aip_secpol.h"
#include "aip_buf.h"
#include "aip_proto.h"
#include "scoreai.h"

#define AIP_DEVICE_PATH  "/dev/score/aip"
#define AIP_MAX_MODELS   16

#ifdef __RCVID_T_SIZE
_Static_assert(sizeof(aip_rcvid_t) >= sizeof(rcvid_t), "receive ID truncated");
#endif

static aip_context_t g_ctx;
static iofunc_attr_t g_attr;   /* attributes of /dev/score/aip */

static void sig_handler(int sig) {
    (void)sig;
    static const char m[] = "score-aip: shutting down\n";
    (void)write(2, m, sizeof(m) - 1);
    _exit(0);
}

/* ── Helper: monotonic ns ────────────────────────────────────── */
static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

/* Has the client behind rcvid asked to unblock? */
static int unblock_pending(aip_rcvid_t rcvid) {
    struct _msg_info info;
    return MsgInfo(rcvid, &info) != -1 && (info.flags & _NTO_MI_UNBLOCK_REQ);
}

/* ── devctl handler ──────────────────────────────────────────── */
static int aip_devctl(resmgr_context_t *ctp, io_devctl_t *msg,
                      RESMGR_OCB_T *ocb) {
    int    status, nbytes = 0;
    void  *data;

    if ((status = iofunc_devctl_default(ctp, msg, ocb)) != _RESMGR_DEFAULT)
        return status;

    data = _DEVCTL_DATA(msg->i);

    /* Reject short or oversized messages before touching the payload. */
    size_t need = 0;
    switch (msg->i.dcmd) {
    case AIP_CMD_LOAD:   need = sizeof(aip_msg_load_t);   break;
    case AIP_CMD_UNLOAD: need = sizeof(aip_msg_unload_t); break;
    case AIP_CMD_INVOKE: need = sizeof(aip_msg_invoke_t); break;
    case AIP_CMD_CANCEL: need = sizeof(aip_msg_cancel_t); break;
    case AIP_CMD_STATUS: need = sizeof(aip_msg_status_t); break;
    default:             return ENOSYS;
    }
    /* msg->i.nbytes is whatever the client claims; ctp->size is what was
     * actually received. Check both, or a short message would make us read
     * (and echo back) bytes left in the buffer by an earlier request.
     * STATUS is receive-only: the client sends just the header. */
    size_t sent = (msg->i.dcmd == AIP_CMD_STATUS) ? 0 : need;
    if (msg->i.nbytes < (int)need ||
        (size_t)ctp->size < sizeof(msg->i) + sent) {
        __atomic_fetch_add(&g_ctx.total_denials, 1, __ATOMIC_RELAXED);
        return EINVAL;
    }

    aip_perm_t perm = (msg->i.dcmd == AIP_CMD_LOAD ||
                       msg->i.dcmd == AIP_CMD_UNLOAD) ? AIP_PERM_LOAD
                                                      : AIP_PERM_INVOKE;
    if (aip_secpol_check(&ctp->info, perm) != 0) {
        __atomic_fetch_add(&g_ctx.total_denials, 1, __ATOMIC_RELAXED);
        return EACCES;
    }

    switch (msg->i.dcmd) {

    case AIP_CMD_LOAD: {
        aip_msg_load_t *m = data;
        m->path[sizeof(m->path) - 1] = '\0';
        m->name[sizeof(m->name) - 1] = '\0';
        if (m->path[0] == '\0' || m->name[0] == '\0') {
            m->result = SCOREAI_EINVAL;
            nbytes = sizeof(*m);
            break;
        }
        m->result = aip_model_load(g_ctx.models, m->path, m->name,
                                   m->max_batch, ctp->info.pid, ocb,
                                   &m->model_id);
        if (g_ctx.verbose)
            fprintf(stderr, "score-aip: load '%s' -> id=%u rc=%d\n",
                    m->name, m->model_id, m->result);
        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_UNLOAD: {
        aip_msg_unload_t *m = data;
        m->result = aip_model_unload(g_ctx.models, m->model_id, ctp->info.pid);
        if (m->result == SCOREAI_EDENIED) return EPERM;
        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_INVOKE: {
        aip_msg_invoke_t *m = data;
        uint64_t t0 = now_ns();
        __atomic_fetch_add(&g_ctx.total_invokes, 1, __ATOMIC_RELAXED);

        if (m->deadline_ns > 0 && now_ns() >= m->deadline_ns) {
            m->result = SCOREAI_ETIMEOUT;
            m->latency_ns = 0;
            m->output_size = 0;
            __atomic_fetch_add(&g_ctx.total_timeouts, 1, __ATOMIC_RELAXED);
            nbytes = sizeof(*m);
            break;
        }

        /* The framework holds the device attribute lock while this handler
         * runs, which would serialise every client. Drop it for the
         * inference and take it back so the framework's unlock balances.
         * Nothing below may touch ocb or attr in between. */
        iofunc_attr_unlock(&g_attr);

        int has_in  = (m->flags & AIP_INVOKE_HAS_INPUT) != 0;
        int has_out = (m->flags & AIP_INVOKE_HAS_OUTPUT) != 0;
        size_t in_sz  = has_in  ? m->input_size : 0;
        size_t out_cap = has_out ? m->output_capacity : 0;
        void *in  = has_in  ? aip_buf_map(m->input_handle, ctp->info.pid,
                                          in_sz, 0) : NULL;
        void *out = has_out ? aip_buf_map(m->output_handle, ctp->info.pid,
                                          out_cap, 1) : NULL;

        size_t out_sz = 0;
        int rc = SCOREAI_EINVAL;
        if ((!has_in || in) && (!has_out || out))
            rc = aip_model_invoke(g_ctx.models, m->model_id, ctp->rcvid,
                                  ctp->info.pid, m->deadline_ns,
                                  unblock_pending, in, in_sz,
                                  out, out_cap, &out_sz);
        if (in)  munmap(in, in_sz);
        if (out) munmap(out, out_cap);

        iofunc_attr_lock(&g_attr);
        uint64_t elapsed = now_ns() - t0;

        if (m->deadline_ns > 0 && now_ns() > m->deadline_ns) {
            m->result = SCOREAI_ETIMEOUT;
            __atomic_fetch_add(&g_ctx.total_timeouts, 1, __ATOMIC_RELAXED);
        } else {
            m->result = rc;
        }

        m->output_size = out_sz;
        m->latency_ns = elapsed;

        if (g_ctx.verbose)
            fprintf(stderr, "score-aip: invoke model=%u lat=%llu us rc=%d\n",
                    m->model_id, (unsigned long long)(elapsed / 1000), m->result);
        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_CANCEL: {
        aip_msg_cancel_t *m = data;
        m->result = aip_model_cancel(g_ctx.models, m->model_id, ctp->info.pid);
        if (m->result == SCOREAI_EDENIED) return EPERM;
        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_STATUS: {
        aip_msg_status_t *m = data;
        aip_model_counts(g_ctx.models, &m->loaded_models, &m->active_invokes);
        m->total_invokes  = __atomic_load_n(&g_ctx.total_invokes,  __ATOMIC_RELAXED);
        m->total_timeouts = __atomic_load_n(&g_ctx.total_timeouts, __ATOMIC_RELAXED);
        m->total_denials  = __atomic_load_n(&g_ctx.total_denials,  __ATOMIC_RELAXED);
        m->result = SCOREAI_EOK;
        nbytes = sizeof(*m);
        break;
    }

    default:
        return ENOSYS;
    }

    msg->o.ret_val = EOK;
    msg->o.nbytes  = nbytes;
    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + nbytes);
}

/* ── Unblock handler ─────────────────────────────────────────
 * The kernel sends this when a client's TimerTimeout fires (or the client
 * is signalled or killed) while it is reply-blocked on us. Because our
 * channel has _NTO_CHF_UNBLOCK, the client stays blocked until we reply.
 * Every request here is answered by the thread working on it, so this
 * handler only stops the job and never replies itself.
 */
static int aip_unblock(resmgr_context_t *ctp, io_pulse_t *msg,
                       RESMGR_OCB_T *ocb) {
    int status = iofunc_unblock_default(ctp, msg, ocb);
    if (status != _RESMGR_DEFAULT)
        return status;

    /* Check the request is still pending: the pulse may be stale. */
    if (unblock_pending(ctp->rcvid) &&
        aip_model_cancel_by_rcvid(g_ctx.models, ctp->rcvid) && g_ctx.verbose)
        fprintf(stderr, "score-aip: unblock rcvid=%ld -> job cancelled\n",
                (long)ctp->rcvid);
    return _RESMGR_NOREPLY;
}

/* ── Close handler ───────────────────────────────────────────
 * Runs when the last descriptor for a connection is closed, including
 * when the client dies. Its models are released so slots cannot leak and a
 * later process that reuses the PID cannot inherit them.
 */
static int aip_close_ocb(resmgr_context_t *ctp, void *reserved,
                         RESMGR_OCB_T *ocb) {
    aip_model_release_conn(g_ctx.models, ocb);
    return iofunc_close_ocb_default(ctp, reserved, ocb);
}

/* ── usage ───────────────────────────────────────────────────── */
static void usage(const char *p) {
    fprintf(stderr, "Usage: %s [-b stub] [-v] [-s] [-V]\n"
            "  -s  strict: refuse to start unless a security policy defines "
            "the scoreai permissions\n", p);
}

int main(int argc, char **argv) {
    dispatch_t          *dpp;
    resmgr_connect_funcs_t c_funcs;
    resmgr_io_funcs_t      io_funcs;
    resmgr_attr_t          rattr;
    int                    opt, id;
    const char            *backend = "stub";

    memset(&g_ctx, 0, sizeof(g_ctx));

    while ((opt = getopt(argc, argv, "b:vshV")) != -1) {
        switch (opt) {
        case 'b': backend = optarg; break;
        case 'v': g_ctx.verbose = 1; break;
        case 's': g_ctx.strict  = 1; break;
        case 'V': fprintf(stderr, "score-aip v1.0.0 (score-aip-qnx)\n"); return 0;
        default:  usage(argv[0]); return 1;
        }
    }

    signal(SIGTERM, sig_handler);
    signal(SIGINT,  sig_handler);

    if (g_ctx.verbose)
        fprintf(stderr, "score-aip: starting with backend=%s\n", backend);

    if (aip_secpol_init(g_ctx.strict) != 0) {
        fprintf(stderr, "score-aip: cannot set up permission checks: %s\n",
                strerror(errno));
        return 1;
    }

    g_ctx.models = aip_model_mgr_create(backend, AIP_MAX_MODELS);
    if (!g_ctx.models) {
        fprintf(stderr, "score-aip: backend init failed\n");
        return 1;
    }

    dpp = dispatch_create();
    if (!dpp) { perror("dispatch_create"); return 1; }

    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max   = 4;
    rattr.msg_max_size = 4096;

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &c_funcs,
                     _RESMGR_IO_NFUNCS, &io_funcs);
    io_funcs.devctl  = aip_devctl;
    io_funcs.unblock = aip_unblock;
    io_funcs.close_ocb = aip_close_ocb;

    iofunc_attr_init(&g_attr, S_IFCHR | 0666, NULL, NULL);

    mkdir("/dev/score", 0755);

    id = resmgr_attach(dpp, &rattr, AIP_DEVICE_PATH,
                       _FTYPE_ANY, 0,
                       &c_funcs, &io_funcs, &g_attr);
    if (id == -1) {
        fprintf(stderr, "score-aip: resmgr_attach failed: %s\n",
                strerror(errno));
        return 1;
    }

    fprintf(stderr, "score-aip: listening on %s (backend=%s)\n",
            AIP_DEVICE_PATH, backend);

    /* Thread pool: while one worker is busy inside a slow inference,
     * another can receive the unblock pulse and new clients' requests.
     * Priority inheritance still applies per worker. */
    thread_pool_attr_t pattr;
    memset(&pattr, 0, sizeof(pattr));
    pattr.handle        = dpp;
    pattr.context_alloc = (__typeof__(pattr.context_alloc))dispatch_context_alloc;
    pattr.context_free  = (__typeof__(pattr.context_free))dispatch_context_free;
    pattr.block_func    = (__typeof__(pattr.block_func))dispatch_block;
    pattr.unblock_func  = (__typeof__(pattr.unblock_func))dispatch_unblock;
    pattr.handler_func  = (__typeof__(pattr.handler_func))dispatch_handler;
    pattr.lo_water      = 2;
    pattr.hi_water      = 4;
    pattr.increment     = 1;
    pattr.maximum       = AIP_POOL_MAX_THREADS;

    thread_pool_t *tpp = thread_pool_create(&pattr, POOL_FLAG_EXIT_SELF);
    if (!tpp) { perror("thread_pool_create"); return 1; }
    thread_pool_start(tpp);   /* returns when a worker calls pthread_exit/exit */

    fprintf(stderr, "score-aip: shutting down\n");
    aip_model_mgr_destroy(g_ctx.models);
    return 0;
}
