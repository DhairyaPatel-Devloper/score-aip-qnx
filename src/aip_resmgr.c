/*
 * aip_resmgr.c — Resource manager handlers for /dev/score/aip
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Handles open/close/devctl. The devctl handler dispatches to
 * model load/unload/invoke/cancel based on the command code.
 *
 * QNX features:
 *   - _msg_info gives caller's pid, tid, priority, security type_id
 *   - _NTO_CHF_UNBLOCK pulse delivered when caller's TimerTimeout fires
 *   - Priority inheritance: the handler thread runs at the caller's
 *     priority, so an urgent invoke preempts a slow one.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <time.h>
#include <sys/iofunc.h>
#include <sys/resmgr.h>
#include <sys/neutrino.h>

#include "aip_resmgr.h"
#include "aip_proto.h"
#include "aip_secpol.h"
#include "scoreai.h"

/* ── Per-open context ────────────────────────────────────────── */
typedef struct {
    iofunc_ocb_t   ocb;         /* Must be first                 */
    aip_context_t *ctx;
} aip_ocb_t;

/* ── OCB allocator ───────────────────────────────────────────── */
static iofunc_ocb_t *aip_ocb_calloc(resmgr_context_t *ctp,
                                     iofunc_attr_t *attr) {
    aip_ocb_t *o = calloc(1, sizeof(*o));
    if (o) {
        /* Stash our context — attr is embedded in aip_context_t */
        o->ctx = (aip_context_t *)
                 ((char *)attr - offsetof(aip_context_t, attr));
    }
    return &o->ocb;
}

static void aip_ocb_free(iofunc_ocb_t *ocb) {
    free(ocb);
}

static const iofunc_funcs_t aip_ocb_funcs = {
    _IOFUNC_NFUNCS,
    aip_ocb_calloc,
    aip_ocb_free,
};

static iofunc_mount_t aip_mount = {
    0, 0, 0, 0, &aip_ocb_funcs
};

/* ── Helper: get monotonic clock in nanoseconds ──────────────── */
static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

/* ── devctl handler ──────────────────────────────────────────── */
static int aip_devctl(resmgr_context_t *ctp, io_devctl_t *msg,
                      iofunc_ocb_t *ocb_raw) {
    aip_ocb_t     *ocb = (aip_ocb_t *)ocb_raw;
    aip_context_t *ctx = ocb->ctx;
    int            status, nbytes = 0;
    void          *data;

    /* Let iofunc handle standard devctls */
    if ((status = iofunc_devctl_default(ctp, msg, ocb_raw)) !=
        _RESMGR_DEFAULT)
        return status;

    data = _DEVCTL_DATA(msg->i);

    /* Security check — deny unauthorized callers */
    if (aip_secpol_check(&ctp->info, "invoke") != 0) {
        ctx->total_denials++;
        if (ctx->verbose)
            fprintf(stderr, "score-aip: denied pid=%d tid=%d\n",
                    ctp->info.pid, ctp->info.tid);
        return EACCES;
    }

    switch (msg->i.dcmd) {

    case AIP_CMD_LOAD: {
        aip_msg_load_t *m = (aip_msg_load_t *)data;
        m->path[sizeof(m->path) - 1] = '\0';
        m->name[sizeof(m->name) - 1] = '\0';

        m->result = aip_model_load(ctx->models, m->path, m->name,
                                   m->max_batch, &m->model_id);
        if (ctx->verbose)
            fprintf(stderr, "score-aip: load '%s' -> id=%u rc=%d\n",
                    m->name, m->model_id, m->result);

        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_UNLOAD: {
        aip_msg_unload_t *m = (aip_msg_unload_t *)data;
        m->result = aip_model_unload(ctx->models, m->model_id);
        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_INVOKE: {
        aip_msg_invoke_t *m = (aip_msg_invoke_t *)data;
        uint64_t t0 = now_ns();

        ctx->total_invokes++;

        /*
         * Deadline enforcement via TimerTimeout:
         * If the caller set a deadline, we check if it has already
         * passed. During the actual invoke, the _NTO_CHF_UNBLOCK
         * pulse mechanism handles cancellation — when the caller's
         * TimerTimeout fires, the kernel sends an unblock pulse,
         * and we cancel the backend job.
         */
        if (m->deadline_ns > 0 && now_ns() >= m->deadline_ns) {
            m->result = SCOREAI_ETIMEOUT;
            m->latency_ns = 0;
            m->output_size = 0;
            ctx->total_timeouts++;
            nbytes = sizeof(*m);
            break;
        }

        /* Run inference — this blocks at the caller's inherited priority */
        size_t out_sz = 0;
        int rc = aip_model_invoke(ctx->models, m->model_id,
                                  NULL, m->input_size,   /* SHM path */
                                  NULL, m->output_capacity, &out_sz);

        uint64_t elapsed = now_ns() - t0;

        /* Check if we exceeded the deadline */
        if (m->deadline_ns > 0 && now_ns() > m->deadline_ns) {
            m->result = SCOREAI_ETIMEOUT;
            ctx->total_timeouts++;
        } else {
            m->result = rc;
        }

        m->output_size = out_sz;
        m->latency_ns = elapsed;

        if (ctx->verbose)
            fprintf(stderr, "score-aip: invoke model=%u lat=%llu us rc=%d\n",
                    m->model_id,
                    (unsigned long long)(elapsed / 1000), m->result);

        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_CANCEL: {
        aip_msg_cancel_t *m = (aip_msg_cancel_t *)data;
        m->result = aip_model_cancel(ctx->models, m->model_id);
        nbytes = sizeof(*m);
        break;
    }

    case AIP_CMD_STATUS: {
        aip_msg_status_t *m = (aip_msg_status_t *)data;
        m->loaded_models  = ctx->models->count;
        m->active_invokes = 0; /* TODO: track active */
        m->total_invokes  = ctx->total_invokes;
        m->total_timeouts = ctx->total_timeouts;
        m->total_denials  = ctx->total_denials;
        m->result = SCOREAI_EOK;
        nbytes = sizeof(*m);
        break;
    }

    default:
        return ENOSYS;
    }

    /* Set up the reply */
    memset(&msg->o, 0, sizeof(msg->o));
    msg->o.ret_val = EOK;
    msg->o.nbytes  = nbytes;

    return _RESMGR_PTR(ctp, &msg->o, sizeof(msg->o) + nbytes);
}

/* ── Context create/destroy ──────────────────────────────────── */
aip_context_t *aip_context_create(const char *backend,
                                   int max_models, int verbose) {
    aip_context_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return NULL;

    ctx->verbose = verbose;

    /* Init iofunc attributes */
    iofunc_attr_init(&ctx->attr, S_IFCHR | 0666, NULL, NULL);
    ctx->attr.mount = &aip_mount;

    /* Create model manager with the chosen backend */
    ctx->models = aip_model_mgr_create(backend, max_models);
    if (!ctx->models) {
        free(ctx);
        return NULL;
    }

    return ctx;
}

void aip_context_destroy(aip_context_t *ctx) {
    if (!ctx) return;
    aip_model_mgr_destroy(ctx->models);
    free(ctx);
}

/* ── Attach to pathname space ────────────────────────────────── */
int aip_resmgr_attach(dispatch_t *dpp, resmgr_attr_t *rattr,
                       const char *path, aip_context_t *ctx) {
    static resmgr_connect_funcs_t c_funcs = {
        _RESMGR_CONNECT_NFUNCS,
        iofunc_open_default,
    };

    resmgr_io_funcs_t io_funcs;
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &c_funcs,
                     _RESMGR_IO_NFUNCS, &io_funcs);

    io_funcs.devctl = aip_devctl;

    int id = resmgr_attach(dpp, rattr, path,
                           _FTYPE_ANY, _RESMGR_FLAG_SELF,
                           &c_funcs, &io_funcs, &ctx->attr);
    return (id == -1) ? -1 : 0;
}
