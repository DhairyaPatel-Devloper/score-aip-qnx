/*
 * backend_stub.c - mock adapter ("aip-stub")
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * S-CORE's AI Platform lists a mock adapter for testing without hardware.
 * The model "file" is text: "delay_ms=<n>". invoke() sleeps that long in 1 ms
 * steps, checking for cancellation and the deadline at every step, then
 * writes a small JSON result. Developer mode accepts "stub:<ms>" paths.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "aip_backend.h"

typedef struct { long delay_ms; } stub_model_t;
typedef struct { stub_model_t *m; } stub_sess_t;

static const char *stub_version(void) { return "1.0.0"; }

static int stub_model_load(const uint8_t *blob, size_t len, const char *params, void **model)
{
    char txt[128];
    size_t n = len < sizeof(txt) - 1 ? len : sizeof(txt) - 1;
    memcpy(txt, blob, n);
    txt[n] = '\0';
    long d = aip_param_long(txt, "delay_ms", 100);
    d = aip_param_long(params, "delay_ms", d);      /* deployment config may override */
    if (d < 0) d = 0;
    if (d > 60000) d = 60000;
    stub_model_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    m->delay_ms = d;
    *model = m;
    return 0;
}

static void stub_model_unload(void *model) { free(model); }

static int stub_session_create(void *model, void **sess)
{
    stub_sess_t *s = calloc(1, sizeof(*s));
    if (!s) return -1;
    s->m = model;
    *sess = s;
    return 0;
}

static void stub_session_destroy(void *sess) { free(sess); }

static int stub_invoke(void *sess, aip_invoke_ctx_t *ctx)
{
    stub_sess_t *s = sess;
    long left = s->m->delay_ms;
    ctx->out_len = 0;
    while (left > 0) {
        if (aip_should_stop(ctx)) return AIP_BE_STOPPED;
        struct timespec ts = { 0, 1000000L };        /* 1 ms */
        nanosleep(&ts, NULL);
        left--;
        ctx->progress++;
    }
    if (aip_should_stop(ctx)) return AIP_BE_STOPPED;
    int n = snprintf((char *)ctx->out, ctx->out_cap,
                     "{\"class\":\"pedestrian\",\"confidence\":0.97,\"delay_ms\":%ld}",
                     s->m->delay_ms);
    if (n < 0 || (size_t)n >= ctx->out_cap) return AIP_BE_EINVAL;
    ctx->out_len = (size_t)n;
    return AIP_BE_OK;
}

static size_t stub_model_bytes(void *model) { (void)model; return sizeof(stub_model_t); }

static int stub_dev_blob(const char *path, uint8_t **blob, size_t *len)
{
    const char *colon = strchr(path, ':');
    long d = colon ? strtol(colon + 1, NULL, 10) : 100;
    char *b = malloc(32);
    if (!b) return -1;
    int n = snprintf(b, 32, "delay_ms=%ld", d);
    *blob = (uint8_t *)b;
    *len = (size_t)n;
    return 0;
}

const aip_backend_t aip_backend_stub = {
    .id = "aip-stub",
    .version = stub_version,
    .model_load = stub_model_load,
    .model_unload = stub_model_unload,
    .session_create = stub_session_create,
    .session_destroy = stub_session_destroy,
    .invoke = stub_invoke,
    .interrupt = NULL,
    .model_bytes = stub_model_bytes,
    .dev_blob = stub_dev_blob,
};
