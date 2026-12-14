/*
 * demo_stress.c - many clients at once, quotas, and cleanup after crashes
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "demo_common.h"

#include <signal.h>
#include <sys/wait.h>

typedef struct { int id, n, ok; } worker_t;

static void *worker(void *arg)
{
    worker_t *w = arg;
    scoreai_t c = demo_open();
    scoreai_session_t s;
    if (scoreai_load(c, "perception", "^1.0.0", &s, NULL, NULL) == SCOREAI_EOK) {
        float in[65], out[4];
        for (int i = 0; i < w->n; i++) {
            demo_scan(in, (double)(i % 50), 20.0);
            scoreai_request_t rq = { .input = in, .input_size = sizeof(in), .output = out,
                                     .output_capacity = sizeof(out), .deadline_ns = scoreai_deadline_from_ms(50) };
            scoreai_result_t r;
            w->ok += scoreai_invoke(c, s, &rq, &r) == SCOREAI_EOK;
        }
    }
    scoreai_close(c);
    return NULL;
}

int main(void)
{
    if (demo_require_model("demo_stress", "perception", "perception-1.0.0")) return 2;
    scoreai_t c = demo_open();
    scoreai_status_t st0, st;
    scoreai_status(c, &st0);

    printf("1. eight clients, 250 requests each\n");
    pthread_t th[8];
    worker_t w[8];
    for (int i = 0; i < 8; i++) { w[i] = (worker_t){ i, 250, 0 }; pthread_create(&th[i], NULL, worker, &w[i]); }
    int ok = 0;
    for (int i = 0; i < 8; i++) { pthread_join(th[i], NULL); ok += w[i].ok; }
    DEMO_EXPECT(ok == 2000, "%d/2000 answered within 50 ms", ok);

    printf("\n2. per-client session quota\n");
    scoreai_session_t s[16];
    int got = 0, rc = 0;
    for (int i = 0; i < 16; i++) {
        rc = scoreai_load(c, "perception", "^1.0.0", &s[i], NULL, NULL);
        if (rc != SCOREAI_EOK) break;
        got++;
    }
    DEMO_EXPECT(got == 8 && rc == SCOREAI_EBUSY, "client got %d sessions, the next one: %s", got, scoreai_strerror(rc));
    for (int i = 0; i < got; i++) scoreai_unload(c, s[i]);

    printf("\n3. a client killed in the middle of requests leaves nothing behind\n");
    pid_t pid = fork();
    if (pid == 0) {
        scoreai_t k = demo_open();
        scoreai_session_t ks[4];
        for (int i = 0; i < 4; i++) scoreai_load(k, "perception", "^1.0.0", &ks[i], NULL, NULL);
        float in[65], out[4];
        demo_scan(in, 10, 10);
        for (;;) {
            scoreai_request_t rq = { .input = in, .input_size = sizeof(in), .output = out, .output_capacity = sizeof(out) };
            scoreai_result_t r;
            scoreai_invoke(k, ks[0], &rq, &r);
        }
    }
    demo_sleep_ms(300);
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
    demo_sleep_ms(300);
    scoreai_status(c, &st);
    DEMO_EXPECT(st.sessions == st0.sessions, "sessions back to %u after SIGKILL", st.sessions);
    DEMO_EXPECT(st.connections == st0.connections, "connections back to %u", st.connections);
    scoreai_close(c);
    return demo_done("demo_stress");
}
