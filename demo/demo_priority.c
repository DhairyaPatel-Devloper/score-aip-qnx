/*
 * demo_priority.c — Priority inheritance demo
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Shows that QNX's priority inheritance makes the service thread
 * run at the caller's priority. An urgent caller (high priority)
 * gets served before a slow caller (low priority), even though
 * the slow caller started first.
 *
 * Run as root to change thread priorities.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <sched.h>
#include <unistd.h>

#include "scoreai.h"

typedef struct {
    const char *label;
    int         priority;
    uint32_t    delay_ms;
    uint32_t    deadline_ms;
} worker_args_t;

static void *worker(void *arg) {
    worker_args_t *w = (worker_args_t *)arg;
    scoreai_t conn;
    scoreai_model_id id;
    scoreai_result_t res;

    /* Set our thread priority */
    struct sched_param sp = { .sched_priority = w->priority };
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);

    scoreai_open(&conn, "/dev/score/aip");

    /* Load a model with the specified delay */
    char path[32];
    snprintf(path, sizeof(path), "stub:%u", w->delay_ms);
    scoreai_model_desc_t desc = { .path = path, .name = w->label };
    scoreai_load(conn, &desc, &id);

    /* Invoke with deadline */
    scoreai_invoke_t req;
    memset(&req, 0, sizeof(req));
    req.model = id;
    if (w->deadline_ms > 0)
        req.deadline_ns = scoreai_deadline_from_ms(w->deadline_ms);

    uint64_t t0 = scoreai_clock_ns();
    scoreai_invoke(conn, &req, &res);
    uint64_t elapsed = (scoreai_clock_ns() - t0) / 1000;

    printf("  [prio=%2d] %-12s  status=%-18s  latency=%6llu us\n",
           w->priority, w->label,
           scoreai_strerror(res.status),
           (unsigned long long)elapsed);

    scoreai_unload(conn, id);
    scoreai_close(conn);
    return NULL;
}

int main(void) {
    printf("=== score-aip-qnx: Priority Inheritance Demo ===\n\n");
    printf("Two threads invoke at different priorities.\n");
    printf("The high-priority thread preempts the low-priority one.\n\n");

    worker_args_t low  = { "slow-job",   10, 500, 0   };
    worker_args_t high = { "urgent-job", 30, 100, 200 };

    pthread_t t_low, t_high;

    /* Start low-priority first */
    pthread_create(&t_low, NULL, worker, &low);
    usleep(50000); /* 50ms head start */

    /* Start high-priority — should preempt */
    pthread_create(&t_high, NULL, worker, &high);

    pthread_join(t_high, NULL);
    pthread_join(t_low, NULL);

    printf("\n=== Demo complete ===\n");
    return 0;
}
