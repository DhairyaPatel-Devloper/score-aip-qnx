/*
 * aip_monitor.c - operating-domain monitor (see aip_monitor.h)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * AIPM v1, little-endian (docs/FORMATS.md):
 *   "AIPM" | u32 version=1 | u32 n inputs | u32 n_groups
 *   n_groups x { u32 first, u32 last, u32 flags (bit 0: 0 = no reading), u32 0,
 *                char name[24], char unit[8] }        (cover every input once)
 *   f32 lo[n] | f32 hi[n]                              (trained bounds)
 *   u32 novelty (0 or 1); if 1: f32 threshold | f32 mean[n] | f32 scale[n] |
 *                               u32 net_len | AIPW v1 network, n in, n out
 * Nothing may follow. Every value is validated before use: the file is
 * signed, but the parser does not rely on that.
 */
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aip_backend.h"
#include "aip_monitor.h"

#define MON_MAX_INPUTS (1u << 16)
#define MON_MAX_GROUPS 16u

typedef struct {
    uint32_t first, last, flags;
    char     name[25], unit[9];
} mon_group_t;

struct aip_monitor {
    uint32_t     n, n_groups;
    mon_group_t  groups[MON_MAX_GROUPS];
    float       *lo, *hi, *mean, *scale;    /* n each, one allocation */
    uint8_t     *no_reading;                /* n: 0 means "no reading" here */
    float        threshold;
    const aip_backend_t *be;                /* runs the novelty network */
    void        *net;
    size_t       bytes;
};

struct aip_monitor_state {
    const aip_monitor_t *m;
    void  *net_sess;
    float *x, *z, *y;                       /* the copy, standardised, reconstructed */
};

static const atomic_int never_stop = AIP_STOP_NONE;

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static float rdf(const uint8_t *p)
{
    uint32_t u = rd32(p);
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static void text_field(char *dst, const uint8_t *src, size_t n)
{
    size_t i = 0;
    for (; i < n && src[i]; i++) dst[i] = (src[i] >= 0x20 && src[i] < 0x7f) ? (char)src[i] : '?';
    dst[i] = '\0';
}

void aip_monitor_free(aip_monitor_t *m)
{
    if (!m) return;
    if (m->net) m->be->model_unload(m->net);
    free(m->lo);
    free(m->no_reading);
    free(m);
}

size_t aip_monitor_bytes(const aip_monitor_t *m) { return m ? m->bytes : 0; }

/* The network must take n inputs and give n outputs: one run on zeros, by
 * the runtime itself, proves both. */
static int net_shape_ok(const aip_monitor_t *m)
{
    void *sess = NULL;
    float *buf = calloc((size_t)m->n * 2, sizeof(float));
    int ok = 0;
    if (buf && m->be->session_create(m->net, &sess) == 0) {
        aip_invoke_ctx_t ctx = { .in = (const uint8_t *)buf, .in_len = (size_t)m->n * sizeof(float),
                                 .out = (uint8_t *)(buf + m->n), .out_cap = (size_t)m->n * sizeof(float),
                                 .cancel = &never_stop };
        ok = m->be->invoke(sess, &ctx) == AIP_BE_OK && ctx.out_len == ctx.out_cap;
        m->be->session_destroy(sess);
    }
    free(buf);
    return ok;
}

int aip_monitor_load(const uint8_t *buf, size_t len, uint32_t n_inputs, aip_monitor_t **out)
{
    *out = NULL;
    if (!buf || len < 16 || memcmp(buf, "AIPM", 4) != 0 || rd32(buf + 4) != 1) return -1;
    uint32_t n = rd32(buf + 8), ng = rd32(buf + 12);
    if (n == 0 || n > MON_MAX_INPUTS || n != n_inputs || ng == 0 || ng > MON_MAX_GROUPS) return -1;
    size_t off = 16;
    if ((len - off) / 48 < ng) return -1;

    aip_monitor_t *m = calloc(1, sizeof(*m));
    uint8_t *seen = calloc(n, 1);
    if (!m || !seen) goto fail;
    m->lo = calloc((size_t)n * 4, sizeof(float));
    m->no_reading = calloc(n, 1);
    if (!m->lo || !m->no_reading) goto fail;
    m->hi = m->lo + n;
    m->mean = m->lo + 2 * (size_t)n;
    m->scale = m->lo + 3 * (size_t)n;
    m->n = n;
    m->n_groups = ng;
    for (uint32_t g = 0; g < ng; g++, off += 48) {
        mon_group_t *G = &m->groups[g];
        G->first = rd32(buf + off);
        G->last = rd32(buf + off + 4);
        G->flags = rd32(buf + off + 8);
        if (G->first > G->last || G->last >= n || (G->flags & ~1u) || rd32(buf + off + 12) != 0) goto fail;
        text_field(G->name, buf + off + 16, 24);
        text_field(G->unit, buf + off + 40, 8);
        if (!G->name[0]) goto fail;
        for (uint32_t i = G->first; i <= G->last; i++) {
            if (seen[i]) goto fail;                       /* groups may not overlap */
            seen[i] = 1;
            m->no_reading[i] = (uint8_t)(G->flags & 1u);
        }
    }
    for (uint32_t i = 0; i < n; i++) if (!seen[i]) goto fail;   /* every input is named */

    if ((len - off) / 8 < n) goto fail;
    for (uint32_t i = 0; i < n; i++) {
        m->lo[i] = rdf(buf + off + 4 * (size_t)i);
        m->hi[i] = rdf(buf + off + 4 * ((size_t)n + i));
        if (!isfinite(m->lo[i]) || !isfinite(m->hi[i]) || m->lo[i] > m->hi[i]) goto fail;
    }
    off += 8 * (size_t)n;
    if (len - off < 4) goto fail;
    uint32_t novelty = rd32(buf + off);
    off += 4;
    if (novelty > 1) goto fail;
    if (novelty) {
        if (len - off < 4) goto fail;
        m->threshold = rdf(buf + off);
        off += 4;
        if (!isfinite(m->threshold) || !(m->threshold > 0.0f)) goto fail;
        if ((len - off) / 8 < n) goto fail;
        for (uint32_t i = 0; i < n; i++) {
            m->mean[i] = rdf(buf + off + 4 * (size_t)i);
            m->scale[i] = rdf(buf + off + 4 * ((size_t)n + i));
            if (!isfinite(m->mean[i]) || !isfinite(m->scale[i]) || !(m->scale[i] > 0.0f)) goto fail;
        }
        off += 8 * (size_t)n;
        if (len - off < 4) goto fail;
        uint32_t net_len = rd32(buf + off);
        off += 4;
        if (net_len != len - off) goto fail;              /* the network is the rest of the file */
        m->be = aip_backend_find("aip-native-mlp");
        if (!m->be || m->be->model_load(buf + off, net_len, "", &m->net) != 0) { m->net = NULL; goto fail; }
        if (!net_shape_ok(m)) goto fail;
    } else if (off != len) {
        goto fail;
    }
    m->bytes = sizeof(*m) + (size_t)n * (4 * sizeof(float) + 1) +
               (m->net && m->be->model_bytes ? m->be->model_bytes(m->net) : 0);
    free(seen);
    *out = m;
    return 0;
fail:
    free(seen);
    aip_monitor_free(m);
    return -1;
}

aip_monitor_state_t *aip_monitor_state_new(const aip_monitor_t *m)
{
    if (!m) return NULL;
    aip_monitor_state_t *s = calloc(1, sizeof(*s));
    float *f = calloc((size_t)m->n * 3, sizeof(float));
    if (!s || !f) { free(s); free(f); return NULL; }
    s->m = m;
    s->x = f;
    s->z = f + m->n;
    s->y = f + 2 * (size_t)m->n;
    if (m->net && m->be->session_create(m->net, &s->net_sess) != 0) {
        free(f);
        free(s);
        return NULL;
    }
    return s;
}

void aip_monitor_state_free(aip_monitor_state_t *s)
{
    if (!s) return;
    if (s->net_sess) s->m->be->session_destroy(s->net_sess);
    free(s->x);
    free(s);
}

static void describe(const aip_monitor_t *m, uint32_t i, float v, char *d, size_t dl)
{
    const mon_group_t *G = &m->groups[0];
    for (uint32_t g = 0; g < m->n_groups; g++)
        if (i >= m->groups[g].first && i <= m->groups[g].last) G = &m->groups[g];
    char label[40];
    if (G->first == G->last) snprintf(label, sizeof(label), "%s", G->name);
    else snprintf(label, sizeof(label), "%s[%u]", G->name, i - G->first);
    int w;
    if (isnan(v))
        w = snprintf(d, dl, "%s is not a number", label);
    else
        w = snprintf(d, dl, "%s %.2f%s%s %s the trained %.2f", label, (double)v, G->unit[0] ? " " : "",
                     G->unit, v < m->lo[i] ? "below" : "above", (double)(v < m->lo[i] ? m->lo[i] : m->hi[i]));
    if (w < 0) d[0] = '\0';
}

int aip_monitor_check(const aip_monitor_t *m, aip_monitor_state_t *s, const void *in, size_t len,
                      aip_monitor_result_t *r, const void **checked)
{
    r->flags = 0;
    r->novelty = 0.0f;
    r->detail[0] = '\0';
    if (checked) *checked = NULL;
    if (!m || !s || !in || len != (size_t)m->n * sizeof(float)) return -1;
    memcpy(s->x, in, len);
    if (checked) *checked = s->x;
    r->flags = AIP_MON_CHECKED;

    int finite = 1;
    for (uint32_t i = 0; i < m->n; i++) {
        float v = s->x[i];
        if (!isfinite(v)) finite = 0;
        if (m->no_reading[i] && v == 0.0f) continue;
        if (isnan(v) || v < m->lo[i] || v > m->hi[i]) {
            if (!(r->flags & AIP_MON_BOUNDS)) describe(m, i, v, r->detail, sizeof(r->detail));
            r->flags |= AIP_MON_BOUNDS;
        }
    }
    if (m->net && finite) {
        for (uint32_t i = 0; i < m->n; i++) s->z[i] = (s->x[i] - m->mean[i]) / m->scale[i];
        aip_invoke_ctx_t ctx = { .in = (const uint8_t *)s->z, .in_len = len,
                                 .out = (uint8_t *)s->y, .out_cap = len, .cancel = &never_stop };
        if (m->be->invoke(s->net_sess, &ctx) == AIP_BE_OK && ctx.out_len == len) {
            double sum = 0.0;
            uint32_t used = 0;
            for (uint32_t i = 0; i < m->n; i++) {
                if (m->no_reading[i] && s->x[i] == 0.0f) continue;
                double e = (double)s->y[i] - (double)s->z[i];
                sum += e * e;
                used++;
            }
            r->novelty = used ? (float)(sum / used) / m->threshold : 0.0f;
            if (r->novelty > 1.0f) {
                r->flags |= AIP_MON_NOVEL;
                if (!r->detail[0] && snprintf(r->detail, sizeof(r->detail),
                                              "novelty %.2fx the training threshold", (double)r->novelty) < 0)
                    r->detail[0] = '\0';
            }
        }
    }
    return 0;
}
