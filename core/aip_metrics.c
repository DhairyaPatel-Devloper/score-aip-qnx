/*
 * aip_metrics.c - per-model request metrics
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "aip_metrics.h"

#include <stdlib.h>
#include <string.h>

#include "scoreai.h"
#include "aip_util.h"

void aip_metrics_init(aip_metrics_t *m)
{
    memset(m, 0, sizeof(*m));
    aip_mutex_init_pi(&m->mtx);
}

void aip_metrics_destroy(aip_metrics_t *m)
{
    pthread_mutex_destroy(&m->mtx);
}

void aip_metrics_record(aip_metrics_t *m, int result, uint64_t latency_ns)
{
    pthread_mutex_lock(&m->mtx);
    m->invokes++;
    switch (result) {
    case SCOREAI_EOK:      m->ok++; break;
    case SCOREAI_ETIMEOUT: m->timeouts++; break;
    case SCOREAI_EPARTIAL: m->partials++; break;
    case SCOREAI_ECANCEL:  m->cancels++; break;
    default:               m->errors++; break;
    }
    m->last_ns = latency_ns;
    if (latency_ns > m->max_ns) m->max_ns = latency_ns;
    m->window[m->wpos] = latency_ns;
    m->wpos = (m->wpos + 1) % AIP_METRICS_WINDOW;
    if (m->wcount < AIP_METRICS_WINDOW) m->wcount++;
    pthread_mutex_unlock(&m->mtx);
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

void aip_metrics_snapshot(aip_metrics_t *m, uint64_t *invokes, uint64_t *ok,
                          uint64_t *timeouts, uint64_t *partials, uint64_t *cancels,
                          uint64_t *errors, uint64_t *p50, uint64_t *p99,
                          uint64_t *max, uint64_t *last)
{
    uint64_t tmp[AIP_METRICS_WINDOW];
    uint32_t n;
    pthread_mutex_lock(&m->mtx);
    *invokes = m->invokes; *ok = m->ok; *timeouts = m->timeouts;
    *partials = m->partials; *cancels = m->cancels; *errors = m->errors;
    *max = m->max_ns; *last = m->last_ns;
    n = m->wcount;
    memcpy(tmp, m->window, n * sizeof(uint64_t));
    pthread_mutex_unlock(&m->mtx);
    if (n == 0) { *p50 = *p99 = 0; return; }
    qsort(tmp, n, sizeof(uint64_t), cmp_u64);
    *p50 = tmp[(n - 1) / 2];
    *p99 = tmp[(uint32_t)((n - 1) * 0.99)];
}
