/*
 * backend_stub.c — Mock inference backend for testing
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Simulates inference with a configurable delay.
 * Used for demos and testing deadline enforcement
 * without needing real ML models or onnxruntime.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <pthread.h>
#include <errno.h>

#include "aip_model.h"

typedef struct {
    int verbose;
} stub_ctx_t;

typedef struct {
    char     name[64];
    uint32_t delay_ms;     /* Simulated inference time */
    volatile int cancelled;
} stub_model_t;

static int stub_init(void **priv) {
    stub_ctx_t *ctx = calloc(1, sizeof(*ctx));
    if (!ctx) return -1;
    if (!ctx) return -1;
    *priv = ctx;
    return 0;
}

static void stub_fini(void *priv) {
    free(priv);
}

static int stub_load(void *priv, const char *path, const char *name,
                     uint32_t max_batch, void **model_priv) {
    (void)priv; (void)max_batch;

    stub_model_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    if (!m) return -1;

    strncpy(m->name, name, sizeof(m->name) - 1);

    /*
     * Parse delay from path: "stub:<ms>" e.g. "stub:500"
     * Default: 100ms
     */
    const char *colon = strchr(path, ':');
    long d = colon ? strtol(colon + 1, NULL, 10) : 100;
    if (d < 0) d = 0;
    if (d > 10000) d = 10000;   /* clamp: a model must not hold a worker for minutes */
    m->delay_ms = (uint32_t)d;

    m->cancelled = 0;
    *model_priv = m;
    return 0;
}

static void stub_unload(void *priv, void *model_priv) {
    (void)priv;
    free(model_priv);
}

static int stub_invoke(void *priv, void *model_priv,
                       const void *input, size_t input_size,
                       void *output, size_t output_cap,
                       size_t *output_size) {
    (void)priv; (void)input; (void)input_size;
    stub_model_t *m = (stub_model_t *)model_priv;

    m->cancelled = 0;

    /* Simulate inference with nanosleep, checking for cancel */
    uint32_t remaining_ms = m->delay_ms;
    while (remaining_ms > 0 && !m->cancelled) {
        uint32_t chunk = (remaining_ms > 10) ? 10 : remaining_ms;
        struct timespec ts = {
            .tv_sec  = chunk / 1000,
            .tv_nsec = (chunk % 1000) * 1000000L
        };
        nanosleep(&ts, NULL);
        remaining_ms -= chunk;
    }

    if (m->cancelled) {
        *output_size = 0;
        return -1;  /* Cancelled */
    }

    /* Write a mock result */
    const char *result = "{ \"class\": \"pedestrian\", \"confidence\": 0.97 }";
    size_t rlen = strlen(result) + 1;
    if (output && output_cap >= rlen) {
        memcpy(output, result, rlen);
        *output_size = rlen;
    } else {
        *output_size = rlen;
    }

    return 0;
}

static int stub_cancel(void *priv, void *model_priv) {
    (void)priv;
    stub_model_t *m = (stub_model_t *)model_priv;
    m->cancelled = 1;
    return 0;
}

const aip_backend_ops_t aip_backend_stub = {
    .name    = "stub",
    .init    = stub_init,
    .fini    = stub_fini,
    .load    = stub_load,
    .unload  = stub_unload,
    .invoke  = stub_invoke,
    .cancel  = stub_cancel,
};
