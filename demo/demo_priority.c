/*
 * demo_priority.c - no head-of-line blocking between clients
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A low-priority client starts a 500 ms request; 50 ms later a high-priority
 * client sends a 1 ms request with a 50 ms deadline. In v0.1 the resource
 * manager held its attribute lock through inference, so the second request
 * waited for the first and missed its deadline. v0.2 releases the lock (and
 * runs QM work on its own workers), so the urgent request is served at once.
 */
#include "demo_common.h"

typedef struct { int prio; const char *path; uint32_t deadline_ms; int domain; int delay_ms; scoreai_result_t r; int rc; int prio_ok; } req_t;

static void *client(void *arg)
{
    req_t *q = arg;
    demo_sleep_ms((unsigned)q->delay_ms);
    q->prio_ok = demo_set_prio(q->prio) == 0;
    scoreai_t c = demo_open();
    scoreai_session_t s;
    q->rc = scoreai_load_dev(c, "aip-stub", q->path, q->domain == SCOREAI_DOMAIN_SAFETY ? "stub-urgent" : "stub-slow",
                             q->domain, &s);
    if (q->rc == SCOREAI_EOK) {
        char out[128];
        scoreai_request_t rq = { .input = "x", .input_size = 1, .output = out, .output_capacity = sizeof(out),
                                 .deadline_ns = q->deadline_ms ? scoreai_deadline_from_ms(q->deadline_ms) : 0 };
        q->rc = scoreai_invoke(c, s, &rq, &q->r);
    }
    scoreai_close(c);
    return NULL;
}

int main(void)
{
    /* Both in the safety domain, so both run in resource-manager threads at
     * their own priority: this is the case the v0.1 lock serialised. */
    req_t slow = { 10, "stub:500", 0, SCOREAI_DOMAIN_SAFETY, 0, { 0 }, 0, 0 };
    req_t fast = { 30, "stub:1", 50, SCOREAI_DOMAIN_SAFETY, 50, { 0 }, 0, 0 };
    pthread_t a, b;
    pthread_create(&a, NULL, client, &slow);
    pthread_create(&b, NULL, client, &fast);
    pthread_join(a, NULL);
    pthread_join(b, NULL);
    if (slow.rc == SCOREAI_EDENIED || fast.rc == SCOREAI_EDENIED) {
        printf("demo_priority needs the service in developer mode (-D); skipped\n");
        return 0;
    }
    printf("slow request (prio 10, 500 ms): %s after %.1f ms\n", scoreai_strerror(slow.rc), demo_ms(slow.r.total_ns));
    printf("urgent request (prio 30, 1 ms, deadline 50 ms): %s after %.1f ms\n", scoreai_strerror(fast.rc),
           demo_ms(fast.r.total_ns));
    DEMO_EXPECT(fast.rc == SCOREAI_EOK && demo_ms(fast.r.total_ns) < 50.0,
                "urgent request was not blocked behind the slow one");
    DEMO_EXPECT(slow.rc == SCOREAI_EOK, "slow request still completed");
    /* Which priority did the service run each request at? On QNX the thread
     * that receives a message runs at the sender's priority, so this is the
     * client's own; a Linux socket server keeps its thread's priority. */
    printf("inside the service: slow request ran at priority %d, urgent at %d\n", slow.r.served_prio,
           fast.r.served_prio);
#ifdef __QNX__
    if (slow.prio_ok && fast.prio_ok) {
        DEMO_EXPECT(fast.r.served_prio == 30 && slow.r.served_prio == 10,
                    "each request ran at its client's priority (message-driven priority inheritance)");
    } else {
        printf("clients could not set priorities 10 and 30; inheritance check skipped\n");
    }
#else
    printf("(Linux: the service thread keeps its own priority; QNX runs each at its client's)\n");
#endif
    return demo_done("demo_priority");
}
