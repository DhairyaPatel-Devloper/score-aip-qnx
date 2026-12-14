/*
 * aip_backend.h - inference runtime interface ("ModelAPI" adapter)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * S-CORE's AI Platform asks for a thin, vendor-agnostic adapter layer with
 * backends chosen at build time. Each backend in backends/ implements this
 * table; backends/aip_backends.c lists the ones compiled in (make BACKENDS=).
 *
 * Rules for backends:
 *  - model_load() gets the verified bytes of the model file. Do not reopen
 *    the file: the bytes in memory are the ones whose digest was checked.
 *  - session_create() allocates everything invoke() needs. invoke() must not
 *    allocate on the heap, so a request cannot fail for lack of memory and
 *    its run time does not depend on the allocator.
 *  - invoke() must call aip_should_stop() at safe points (per layer, per
 *    token, every few milliseconds) and return AIP_BE_STOPPED when it is true,
 *    leaving any partial output in ctx->out / ctx->out_len.
 *  - Inputs are untrusted and may be in shared memory the client can still
 *    write: copy anything you parse before you validate it.
 */
#ifndef AIP_BACKEND_H
#define AIP_BACKEND_H

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#include "aip_util.h"

enum {
    AIP_BE_OK      = 0,
    AIP_BE_STOPPED = 1,    /* cancelled or deadline reached; partial output may exist */
    AIP_BE_EINVAL  = -1,   /* bad input for this model */
    AIP_BE_ERROR   = -2    /* runtime failure */
};

/* Why a job stops early (value stored in the job's cancel flag) */
enum {
    AIP_STOP_NONE       = 0,
    AIP_STOP_DEADLINE   = 1,   /* client deadline (unblock pulse / client timer) */
    AIP_STOP_CANCEL     = 2,   /* explicit cancel */
    AIP_STOP_DISCONNECT = 3    /* client went away */
};

typedef struct aip_invoke_ctx {
    const uint8_t *in;
    size_t         in_len;
    uint8_t       *out;
    size_t         out_cap;
    size_t         out_len;        /* set by the backend */
    uint32_t       progress;       /* set by the backend: tokens, layers */
    int            partial_ok;     /* caller accepts partial output */
    const atomic_int *cancel;      /* AIP_STOP_* reason, set from another thread */
    uint64_t       deadline_ns;    /* absolute CLOCK_MONOTONIC, 0 = none */
} aip_invoke_ctx_t;

static inline int aip_should_stop(const aip_invoke_ctx_t *c)
{
    if (atomic_load_explicit(c->cancel, memory_order_relaxed) != AIP_STOP_NONE) return 1;
    return c->deadline_ns != 0 && aip_now_ns() >= c->deadline_ns;
}

typedef struct aip_backend {
    const char *id;                    /* runtime id used in manifests, e.g. "aip-native-mlp" */
    const char *(*version)(void);      /* runtime SemVer, e.g. "1.0.0" */
    /* params: "key=value key=value" from the deployment config (may be "") */
    int    (*model_load)(const uint8_t *blob, size_t len, const char *params, void **model);
    void   (*model_unload)(void *model);
    int    (*session_create)(void *model, void **sess);
    void   (*session_destroy)(void *sess);
    int    (*invoke)(void *sess, aip_invoke_ctx_t *ctx);
    void   (*interrupt)(void *sess);   /* optional, from another thread: abort a run */
    size_t (*model_bytes)(void *model);
    /* Developer mode: build a model blob from a path string ("stub:500").
     * Optional; NULL means dev paths are read as files. */
    int    (*dev_blob)(const char *path, uint8_t **blob, size_t *len);
    /* 1 for a runtime that breaks a rule above for safety work (allocates in
     * invoke(), or runs code whose timing we cannot bound): the service does
     * not activate or load its models in the safety domain. */
    int    qm_only;
} aip_backend_t;

/* version() returns "0.0.0" for a runtime that is compiled in but cannot run
 * on this computer (a library is missing): its packages fail verification
 * with RUNTIME_INCOMPATIBLE, and aip_backend_list() shows it "unavailable". */

/* Registry of compiled-in backends (backends/aip_backends.c) */
const aip_backend_t *aip_backend_find(const char *id);
const aip_backend_t *aip_backend_at(int i);   /* NULL past the end */
void aip_backend_list(char *out, size_t cap); /* "aip-stub 1.0.0,aip-native-mlp 1.0.0" */

/* Parse "key=value" out of a params string; returns def if absent. */
long aip_param_long(const char *params, const char *key, long def);

#endif
