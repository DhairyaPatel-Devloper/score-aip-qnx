/*
 * demo_priority.c — Priority inheritance demo
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A low-priority caller starts a slow inference, then a high-priority
 * caller asks for a fast one with a deadline. The urgent request must
 * complete while the slow one is still running: the service handles them
 * on separate threads, each at its caller's (inherited) priority.
 *
 * Exit code 0 = the urgent request met its deadline.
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
    int         status;         /* out: result of the invoke */
} worker_args_t;

static void *worker(void *arg) {
    worker_args_t *w = (worker_args_t *)arg;
    scoreai_t conn;
    scoreai_model_id id;
    scoreai_result_t res;

    /* Set our thread priority */
    struct sched_param sp = { .sched_priority = w->priority };
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);

    w->status = SCOREAI_EINTERNAL;
    if (scoreai_open(&conn, "/dev/score/aip") != SCOREAI_EOK)
        return NULL;

    /* Load a model with the specified delay */
    char path[32];
    snprintf(path, sizeof(path), "stub:%u", w->delay_ms);
    scoreai_model_desc_t desc = { .path = path, .name = w->label };
    if (scoreai_load(conn, &desc, &id) != SCOREAI_EOK) {
        scoreai_close(conn);
        return NULL;
    }

    /* Invoke with deadline */
    scoreai_invoke_t req;
    memset(&req, 0, sizeof(req));
    memset(&res, 0, sizeof(res));
    req.model = id;
    if (w->deadline_ms > 0)
        req.deadline_ns = scoreai_deadline_from_ms(w->deadline_ms);

    uint64_t t0 = scoreai_clock_ns();
    w->status = scoreai_invoke(conn, &req, &res);
    uint64_t elapsed = (scoreai_clock_ns() - t0) / 1000;

    printf("  [prio=%2d] %-12s  status=%-18s  latency=%6llu us\n",
           w->priority, w->label,
           scoreai_strerror(w->status),
           (unsigned long long)elapsed);

    scoreai_unload(conn, id);
    scoreai_close(conn);
    return NULL;
}

int main(void) {
    printf("=== score-aip-qnx: Priority Inheritance Demo ===\n\n");
    printf("Two threads invoke at different priorities.\n");
    printf("The urgent one must not wait for the slow one.\n\n");

    worker_args_t low  = { "slow-job",   10, 2000, 0,   0 };
    worker_args_t high = { "urgent-job", 30,   50, 300, 0 };

    pthread_t t_low, t_high;

    /* Start low-priority first */
    pthread_create(&t_low, NULL, worker, &low);
    usleep(200000); /* make sure the slow job is running */

    /* Start high-priority while the slow job is in progress */
    pthread_create(&t_high, NULL, worker, &high);

    pthread_join(t_high, NULL);
    pthread_join(t_low, NULL);

    int ok = high.status == SCOREAI_EOK && low.status == SCOREAI_EOK;
    printf("\nRESULT: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
