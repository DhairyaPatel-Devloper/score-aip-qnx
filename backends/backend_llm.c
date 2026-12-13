/*
 * backend_llm.c - native small language model runtime ("aip-native-llm")
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A Llama-style decoder (RMSNorm, rotary position embedding, SwiGLU, tied
 * embeddings) with character tokens, in the AIPL v1 format (docs/FORMATS.md).
 * The forward pass follows Andrej Karpathy's llama2.c (MIT licence) so a model
 * trained by tools/train/train_planner.py gives the same greedy output here.
 *
 * Anytime inference: the backend checks for cancellation and the deadline
 * before every token. When it has to stop, the text generated so far stays in
 * the output buffer, so a planner client gets a partial plan, not nothing.
 *
 * Input:  prompt text (characters in the model vocabulary), e.g.
 *         "SCENE pedestrian 18m ego 42kmh wet\n"
 * Output: generated text, up to and including '\n', at most max_new_tokens
 *         (deployment parameter, default 96).
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "aip_backend.h"

typedef struct {
    int dim, hidden, n_layers, n_heads, vocab, seq_len;
    char vocab_chars[256];
    int  char_to_id[256];
    float *tok, *rms_att, *wq, *wk, *wv, *wo, *rms_ffn, *w1, *w2, *w3, *rms_final;
    float *storage;
    size_t bytes;
    int max_new;
} llm_model_t;

typedef struct {
    llm_model_t *m;
    float *x, *xb, *xb2, *hb, *hb2, *q, *att, *logits;
    float *kcache, *vcache;      /* n_layers x seq_len x dim */
    char  prompt[512];
} llm_sess_t;

static const char *llm_version(void) { return "1.0.0"; }

static int32_t rdi(const uint8_t *p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

static int llm_model_load(const uint8_t *blob, size_t len, const char *params, void **model)
{
    if (len < 32 || memcmp(blob, "AIPL", 4) != 0 || rdi(blob + 4) != 1) return -1;
    llm_model_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    m->dim = rdi(blob + 8);
    m->hidden = rdi(blob + 12);
    m->n_layers = rdi(blob + 16);
    m->n_heads = rdi(blob + 20);
    m->vocab = rdi(blob + 24);
    m->seq_len = rdi(blob + 28);
    if (m->dim < 8 || m->dim > 4096 || m->hidden < 8 || m->hidden > 16384 ||
        m->n_layers < 1 || m->n_layers > 64 || m->n_heads < 1 || m->dim % m->n_heads ||
        (m->dim / m->n_heads) % 2 || m->vocab < 2 || m->vocab > 255 ||
        m->seq_len < 8 || m->seq_len > 4096) {
        free(m);
        return -1;
    }
    size_t off = 32;
    size_t vpad = ((size_t)m->vocab + 3) & ~(size_t)3;
    if (off + vpad > len) { free(m); return -1; }
    for (int i = 0; i < 256; i++) m->char_to_id[i] = -1;
    for (int i = 0; i < m->vocab; i++) {
        unsigned char c = blob[off + (size_t)i];
        if (c == 0 || m->char_to_id[c] != -1) { free(m); return -1; }
        m->vocab_chars[i] = (char)c;
        m->char_to_id[c] = i;
    }
    off += vpad;
    size_t D = (size_t)m->dim, H = (size_t)m->hidden, L = (size_t)m->n_layers, V = (size_t)m->vocab;
    size_t floats = V * D + L * D + 4 * L * D * D + L * D + 3 * L * H * D + D;
    if ((len - off) / 4 != floats || (len - off) % 4) { free(m); return -1; }
    m->storage = malloc(floats * sizeof(float));
    if (!m->storage) { free(m); return -1; }
    memcpy(m->storage, blob + off, floats * sizeof(float));
    m->bytes = floats * sizeof(float);
    float *p = m->storage;
    m->tok = p;       p += V * D;
    m->rms_att = p;   p += L * D;
    m->wq = p;        p += L * D * D;
    m->wk = p;        p += L * D * D;
    m->wv = p;        p += L * D * D;
    m->wo = p;        p += L * D * D;
    m->rms_ffn = p;   p += L * D;
    m->w1 = p;        p += L * H * D;
    m->w2 = p;        p += L * D * H;
    m->w3 = p;        p += L * H * D;
    m->rms_final = p;
    m->max_new = (int)aip_param_long(params, "max_new_tokens", 96);
    if (m->max_new < 1) m->max_new = 1;
    if (m->max_new > m->seq_len) m->max_new = m->seq_len;
    *model = m;
    return 0;
}

static void llm_model_unload(void *model)
{
    llm_model_t *m = model;
    if (!m) return;
    free(m->storage);
    free(m);
}

static int llm_session_create(void *model, void **sess)
{
    llm_model_t *m = model;
    llm_sess_t *s = calloc(1, sizeof(*s));
    if (!s) return -1;
    size_t D = (size_t)m->dim, H = (size_t)m->hidden;
    s->m = m;
    s->x = calloc(D, sizeof(float));
    s->xb = calloc(D, sizeof(float));
    s->xb2 = calloc(D, sizeof(float));
    s->hb = calloc(H, sizeof(float));
    s->hb2 = calloc(H, sizeof(float));
    s->q = calloc(D, sizeof(float));
    s->att = calloc((size_t)m->n_heads * (size_t)m->seq_len, sizeof(float));
    s->logits = calloc((size_t)m->vocab, sizeof(float));
    s->kcache = calloc((size_t)m->n_layers * (size_t)m->seq_len * D, sizeof(float));
    s->vcache = calloc((size_t)m->n_layers * (size_t)m->seq_len * D, sizeof(float));
    if (!s->x || !s->xb || !s->xb2 || !s->hb || !s->hb2 || !s->q || !s->att || !s->logits ||
        !s->kcache || !s->vcache) {
        free(s->x); free(s->xb); free(s->xb2); free(s->hb); free(s->hb2); free(s->q);
        free(s->att); free(s->logits); free(s->kcache); free(s->vcache); free(s);
        return -1;
    }
    *sess = s;
    return 0;
}

static void llm_session_destroy(void *sess)
{
    llm_sess_t *s = sess;
    if (!s) return;
    free(s->x); free(s->xb); free(s->xb2); free(s->hb); free(s->hb2); free(s->q);
    free(s->att); free(s->logits); free(s->kcache); free(s->vcache);
    free(s);
}

static void rmsnorm(float *o, const float *x, const float *w, int n)
{
    float ss = 0.0f;
    for (int i = 0; i < n; i++) ss += x[i] * x[i];
    ss = 1.0f / sqrtf(ss / (float)n + 1e-5f);
    for (int i = 0; i < n; i++) o[i] = w[i] * (ss * x[i]);
}

static void matmul(float *out, const float *x, const float *w, int n, int d)
{
    /* w is d x n (row major): out[i] = sum_j w[i][j] * x[j] */
    for (int i = 0; i < d; i++) {
        const float *row = w + (size_t)i * (size_t)n;
        float v = 0.0f;
        for (int j = 0; j < n; j++) v += row[j] * x[j];
        out[i] = v;
    }
}

static void softmax(float *x, int n)
{
    float mx = x[0];
    for (int i = 1; i < n; i++) if (x[i] > mx) mx = x[i];
    float sum = 0.0f;
    for (int i = 0; i < n; i++) { x[i] = expf(x[i] - mx); sum += x[i]; }
    for (int i = 0; i < n; i++) x[i] /= sum;
}

static void forward(llm_sess_t *s, int token, int pos)
{
    llm_model_t *m = s->m;
    int D = m->dim, H = m->hidden, hs = D / m->n_heads;
    float *x = s->x;
    memcpy(x, m->tok + (size_t)token * (size_t)D, (size_t)D * sizeof(float));
    for (int l = 0; l < m->n_layers; l++) {
        size_t lo = (size_t)l * (size_t)D * (size_t)D;
        float *kc = s->kcache + ((size_t)l * (size_t)m->seq_len + (size_t)pos) * (size_t)D;
        float *vc = s->vcache + ((size_t)l * (size_t)m->seq_len + (size_t)pos) * (size_t)D;
        rmsnorm(s->xb, x, m->rms_att + (size_t)l * (size_t)D, D);
        matmul(s->q, s->xb, m->wq + lo, D, D);
        matmul(kc, s->xb, m->wk + lo, D, D);
        matmul(vc, s->xb, m->wv + lo, D, D);
        for (int i = 0; i < D; i += 2) {           /* RoPE, interleaved pairs */
            int hd = i % hs;
            float freq = 1.0f / powf(10000.0f, (float)hd / (float)hs);
            float val = (float)pos * freq, fcr = cosf(val), fci = sinf(val);
            float q0 = s->q[i], q1 = s->q[i + 1];
            s->q[i] = q0 * fcr - q1 * fci;
            s->q[i + 1] = q0 * fci + q1 * fcr;
            float k0 = kc[i], k1 = kc[i + 1];
            kc[i] = k0 * fcr - k1 * fci;
            kc[i + 1] = k0 * fci + k1 * fcr;
        }
        for (int h = 0; h < m->n_heads; h++) {
            const float *q = s->q + h * hs;
            float *att = s->att + (size_t)h * (size_t)m->seq_len;
            for (int t = 0; t <= pos; t++) {
                const float *k = s->kcache + ((size_t)l * (size_t)m->seq_len + (size_t)t) * (size_t)D + h * hs;
                float score = 0.0f;
                for (int i = 0; i < hs; i++) score += q[i] * k[i];
                att[t] = score / sqrtf((float)hs);
            }
            softmax(att, pos + 1);
            float *xb = s->xb + h * hs;
            memset(xb, 0, (size_t)hs * sizeof(float));
            for (int t = 0; t <= pos; t++) {
                const float *v = s->vcache + ((size_t)l * (size_t)m->seq_len + (size_t)t) * (size_t)D + h * hs;
                float a = att[t];
                for (int i = 0; i < hs; i++) xb[i] += a * v[i];
            }
        }
        matmul(s->xb2, s->xb, m->wo + lo, D, D);
        for (int i = 0; i < D; i++) x[i] += s->xb2[i];
        rmsnorm(s->xb, x, m->rms_ffn + (size_t)l * (size_t)D, D);
        size_t fo = (size_t)l * (size_t)H * (size_t)D;
        matmul(s->hb, s->xb, m->w1 + fo, D, H);
        matmul(s->hb2, s->xb, m->w3 + fo, D, H);
        for (int i = 0; i < H; i++) {
            float v = s->hb[i];
            v = v * (1.0f / (1.0f + expf(-v)));      /* SiLU */
            s->hb[i] = v * s->hb2[i];
        }
        matmul(s->xb, s->hb, m->w2 + fo, H, D);
        for (int i = 0; i < D; i++) x[i] += s->xb[i];
    }
    rmsnorm(x, x, m->rms_final, D);
    matmul(s->logits, x, m->tok, D, m->vocab);      /* tied classifier */
}

static int llm_invoke(void *sess, aip_invoke_ctx_t *ctx)
{
    llm_sess_t *s = sess;
    llm_model_t *m = s->m;
    ctx->out_len = 0;
    if (ctx->in_len == 0 || ctx->in_len >= sizeof(s->prompt) || (int)ctx->in_len >= m->seq_len)
        return AIP_BE_EINVAL;
    memcpy(s->prompt, ctx->in, ctx->in_len);        /* snapshot before validating */
    int n = (int)ctx->in_len;
    for (int i = 0; i < n; i++)
        if (m->char_to_id[(unsigned char)s->prompt[i]] < 0) return AIP_BE_EINVAL;

    int pos = 0;
    for (; pos < n; pos++) {                        /* prefill the prompt */
        if (aip_should_stop(ctx)) return AIP_BE_STOPPED;
        forward(s, m->char_to_id[(unsigned char)s->prompt[pos]], pos);
    }
    int newline = m->char_to_id['\n'];
    for (int g = 0; g < m->max_new && pos < m->seq_len; g++) {
        int best = 0;
        for (int v = 1; v < m->vocab; v++)
            if (s->logits[v] > s->logits[best]) best = v;   /* greedy, ties -> lowest id */
        if (ctx->out_len >= ctx->out_cap) break;
        ctx->out[ctx->out_len++] = (uint8_t)m->vocab_chars[best];
        ctx->progress = (uint32_t)(g + 1);
        if (best == newline) break;
        if (aip_should_stop(ctx)) return AIP_BE_STOPPED;    /* anytime: keep what we have */
        forward(s, best, pos);
        pos++;
    }
    return AIP_BE_OK;
}

static size_t llm_model_bytes(void *model) { return ((llm_model_t *)model)->bytes; }

const aip_backend_t aip_backend_llm = {
    .id = "aip-native-llm",
    .version = llm_version,
    .model_load = llm_model_load,
    .model_unload = llm_model_unload,
    .session_create = llm_session_create,
    .session_destroy = llm_session_destroy,
    .invoke = llm_invoke,
    .interrupt = NULL,
    .model_bytes = llm_model_bytes,
    .dev_blob = NULL,
};
