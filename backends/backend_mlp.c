/*
 * backend_mlp.c - native dense-network runtime ("aip-native-mlp")
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Runs the perception classifier (docs/FORMATS.md, AIPW v1): float32 dense
 * layers with optional ReLU. Small, deterministic, no allocation per request,
 * checks for cancellation between layers.
 *
 * Input:  float32[in_dim]   (raw range scan + ego speed for the perception model)
 * Output: float32[out_dim]  (class scores)
 */
#include <stdlib.h>
#include <string.h>

#include "aip_backend.h"

#define MLP_MAX_LAYERS 16
#define MLP_MAX_WIDTH  4096

typedef struct {
    uint32_t in, out, act;
    float   *w;                 /* out x in, row major */
    float   *b;
} mlp_layer_t;

typedef struct {
    uint32_t    n_layers, in_dim, out_dim, max_width;
    mlp_layer_t layers[MLP_MAX_LAYERS];
    float      *storage;
    size_t      bytes;
} mlp_model_t;

typedef struct {
    mlp_model_t *m;
    float       *a, *b;         /* ping-pong activations */
} mlp_sess_t;

static const char *mlp_version(void) { return "1.0.0"; }

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int mlp_model_load(const uint8_t *blob, size_t len, const char *params, void **model)
{
    (void)params;
    if (len < 16 || memcmp(blob, "AIPW", 4) != 0 || rd32(blob + 4) != 1) return -1;
    uint32_t nl = rd32(blob + 8), in_dim = rd32(blob + 12);
    if (nl == 0 || nl > MLP_MAX_LAYERS || in_dim == 0 || in_dim > MLP_MAX_WIDTH) return -1;
    /* first pass: validate and size */
    size_t off = 16, floats = 0;
    uint32_t prev = in_dim, maxw = in_dim;
    for (uint32_t i = 0; i < nl; i++) {
        if (off + 12 > len) return -1;
        uint32_t li = rd32(blob + off), lo = rd32(blob + off + 4), act = rd32(blob + off + 8);
        if (li != prev || lo == 0 || lo > MLP_MAX_WIDTH || act > 1) return -1;
        size_t n = (size_t)li * lo + lo;
        off += 12;
        if (n > (len - off) / 4) return -1;
        off += n * 4;
        floats += n;
        prev = lo;
        if (lo > maxw) maxw = lo;
    }
    if (off != len) return -1;
    mlp_model_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    m->storage = malloc(floats * sizeof(float));
    if (!m->storage) { free(m); return -1; }
    m->n_layers = nl;
    m->in_dim = in_dim;
    m->out_dim = prev;
    m->max_width = maxw;
    m->bytes = floats * sizeof(float);
    /* second pass: copy into aligned storage */
    off = 16;
    float *dst = m->storage;
    for (uint32_t i = 0; i < nl; i++) {
        mlp_layer_t *L = &m->layers[i];
        L->in = rd32(blob + off);
        L->out = rd32(blob + off + 4);
        L->act = rd32(blob + off + 8);
        off += 12;
        size_t nw = (size_t)L->in * L->out;
        L->w = dst;
        memcpy(L->w, blob + off, nw * 4);
        off += nw * 4;
        dst += nw;
        L->b = dst;
        memcpy(L->b, blob + off, (size_t)L->out * 4);
        off += (size_t)L->out * 4;
        dst += L->out;
    }
    *model = m;
    return 0;
}

static void mlp_model_unload(void *model)
{
    mlp_model_t *m = model;
    if (!m) return;
    free(m->storage);
    free(m);
}

static int mlp_session_create(void *model, void **sess)
{
    mlp_model_t *m = model;
    mlp_sess_t *s = calloc(1, sizeof(*s));
    if (!s) return -1;
    s->m = m;
    s->a = calloc(m->max_width, sizeof(float));
    s->b = calloc(m->max_width, sizeof(float));
    if (!s->a || !s->b) { free(s->a); free(s->b); free(s); return -1; }
    *sess = s;
    return 0;
}

static void mlp_session_destroy(void *sess)
{
    mlp_sess_t *s = sess;
    if (!s) return;
    free(s->a);
    free(s->b);
    free(s);
}

static int mlp_invoke(void *sess, aip_invoke_ctx_t *ctx)
{
    mlp_sess_t *s = sess;
    mlp_model_t *m = s->m;
    ctx->out_len = 0;
    if (ctx->in_len != (size_t)m->in_dim * sizeof(float)) return AIP_BE_EINVAL;
    if (ctx->out_cap < (size_t)m->out_dim * sizeof(float)) return AIP_BE_EINVAL;
    memcpy(s->a, ctx->in, ctx->in_len);   /* snapshot: input may live in shared memory */
    float *x = s->a, *y = s->b;
    for (uint32_t li = 0; li < m->n_layers; li++) {
        if (aip_should_stop(ctx)) return AIP_BE_STOPPED;
        const mlp_layer_t *L = &m->layers[li];
        for (uint32_t o = 0; o < L->out; o++) {
            const float *w = L->w + (size_t)o * L->in;
            float acc = L->b[o];
            for (uint32_t i = 0; i < L->in; i++) acc += w[i] * x[i];
            y[o] = (L->act == 1 && acc < 0.0f) ? 0.0f : acc;
        }
        float *t = x; x = y; y = t;
        ctx->progress = li + 1;
    }
    memcpy(ctx->out, x, (size_t)m->out_dim * sizeof(float));
    ctx->out_len = (size_t)m->out_dim * sizeof(float);
    return AIP_BE_OK;
}

static size_t mlp_model_bytes(void *model) { return ((mlp_model_t *)model)->bytes; }

const aip_backend_t aip_backend_mlp = {
    .id = "aip-native-mlp",
    .version = mlp_version,
    .model_load = mlp_model_load,
    .model_unload = mlp_model_unload,
    .session_create = mlp_session_create,
    .session_destroy = mlp_session_destroy,
    .invoke = mlp_invoke,
    .interrupt = NULL,
    .model_bytes = mlp_model_bytes,
    .dev_blob = NULL,
};
