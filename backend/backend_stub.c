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
#include <errno.h>

#include "aip_model.h"

typedef struct {
    int verbose;
} stub_ctx_t;

typedef struct {
    char     name[64];
    uint32_t delay_ms;     /* Simulated inference time */
} stub_model_t;

static int stub_init(void **priv) {
    stub_ctx_t *ctx = calloc(1, sizeof(*ctx));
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

    *model_priv = m;
    return 0;
}

static void stub_unload(void *priv, void *model_priv) {
    (void)priv;
    free(model_priv);
}

static int stub_invoke(void *priv, void *model_priv, aip_job_t *job,
                       const void *input, size_t input_size,
                       void *output, size_t output_cap,
                       size_t *output_size) {
    (void)priv;
    stub_model_t *m = (stub_model_t *)model_priv;

    /* Simulate inference with nanosleep, checking for cancel and deadline */
    uint32_t remaining_ms = m->delay_ms;
    while (remaining_ms > 0 && !aip_job_should_stop(job)) {
        uint32_t chunk = (remaining_ms > 10) ? 10 : remaining_ms;
        struct timespec ts = {
            .tv_sec  = chunk / 1000,
            .tv_nsec = (chunk % 1000) * 1000000L
        };
        nanosleep(&ts, NULL);
        remaining_ms -= chunk;
    }

    if (aip_job_should_stop(job)) {
        *output_size = 0;
        return -1;  /* Cancelled or past the deadline */
    }

    /* Write a mock result. The byte count and sum come from the input, so a
     * caller can check that its data really reached the backend. */
    if (!output) {
        *output_size = 0;
        return 0;
    }
    uint32_t sum = 0;
    for (size_t i = 0; i < input_size; i++)
        sum += ((const uint8_t *)input)[i];

    char result[160];
    int len = snprintf(result, sizeof(result),
                       "{ \"class\": \"pedestrian\", \"confidence\": 0.97, "
                       "\"input_bytes\": %zu, \"input_sum\": %u }",
                       input_size, sum);
    if (len < 0 || (size_t)len >= output_cap) {
        *output_size = 0;
        return -1;          /* output buffer too small */
    }
    memcpy(output, result, (size_t)len + 1);
    *output_size = (size_t)len + 1;
    return 0;
}

const aip_backend_ops_t aip_backend_stub = {
    .name    = "stub",
    .init    = stub_init,
    .fini    = stub_fini,
    .load    = stub_load,
    .unload  = stub_unload,
    .invoke  = stub_invoke,
    .cancel  = NULL,      /* polls aip_job_should_stop() */
};
