/*
 * aip_metrics.h - per-model request metrics (S-CORE feat_req__ai_platform__observability)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_METRICS_H
#define AIP_METRICS_H

#include <pthread.h>
#include <stdint.h>

#define AIP_METRICS_WINDOW 512

typedef struct {
    pthread_mutex_t mtx;
    uint64_t invokes, ok, timeouts, partials, cancels, errors;
    uint64_t max_ns, last_ns;
    uint64_t window[AIP_METRICS_WINDOW];   /* latency of the last requests */
    uint32_t wpos, wcount;
} aip_metrics_t;

void aip_metrics_init(aip_metrics_t *m);
void aip_metrics_destroy(aip_metrics_t *m);
/* result is a SCOREAI_E* code, latency the service-side time of the request */
void aip_metrics_record(aip_metrics_t *m, int result, uint64_t latency_ns);
void aip_metrics_snapshot(aip_metrics_t *m, uint64_t *invokes, uint64_t *ok,
                          uint64_t *timeouts, uint64_t *partials, uint64_t *cancels,
                          uint64_t *errors, uint64_t *p50, uint64_t *p99,
                          uint64_t *max, uint64_t *last);

#endif
