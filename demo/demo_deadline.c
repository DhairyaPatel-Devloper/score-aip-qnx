/*
 * demo_deadline.c - deadline-bound inference, and anytime answers from the planner
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 *   1. perception (safety domain) answers well inside a 10 ms deadline
 *   2. the planner (QM domain) gives its full plan without a deadline
 *   3. with a deadline at half that time it returns the plan *so far*
 *      (SCOREAI_EPARTIAL) instead of nothing
 *   4. without SCOREAI_F_PARTIAL_OK the same deadline is a plain timeout
 *   5. a 2 s mock job with a 200 ms deadline returns at about 200 ms
 *      (QNX: TimerTimeout + unblock pulse; needs the service in -D mode)
 */
#include "demo_common.h"

int main(void)
{
    scoreai_t c = demo_open();
    scoreai_status_t st;
    scoreai_status(c, &st);
    printf("score-aip on %s, runtimes: %s\n\n", st.os, st.backends);

    /* 1. perception */
    printf("1. perception, 10 ms deadline\n");
    scoreai_session_t ps;
    scoreai_model_info_t pi;
    if (demo_load(c, "perception", NULL, NULL, 0, &ps, &pi) == SCOREAI_EOK) {
        double worst = 0;
        int ok = 0, brake = 0;
        for (int i = 0; i < 20; i++) {
            float in[65], out[4];
            demo_scan(in, i % 2 ? 12.0 : 0.0, 25.0);
            scoreai_request_t rq = { .input = in, .input_size = sizeof(in), .output = out,
                                     .output_capacity = sizeof(out),
                                     .deadline_ns = scoreai_deadline_from_ms(10) };
            scoreai_result_t r;
            if (scoreai_invoke(c, ps, &rq, &r) == SCOREAI_EOK) {
                ok++;
                if (demo_argmax4(out) == 2) brake++;
                if (demo_ms(r.total_ns) > worst) worst = demo_ms(r.total_ns);
            }
        }
        DEMO_EXPECT(ok == 20, "perception %s: %d/20 answered in time, worst %.3f ms", pi.version, ok, worst);
        DEMO_EXPECT(brake == 10, "obstacle at 12 m at 25 m/s classified BRAKE %d/10 times", brake);
    }

    /* 2-4. planner */
    printf("\n2. planner, no deadline\n");
    scoreai_session_t ls;
    scoreai_model_info_t li;
    if (demo_load(c, "planner", NULL, NULL, 0, &ls, &li) == SCOREAI_EOK) {
        const char *scene = "SCENE pedestrian 18m ego 42kmh wet\n";
        char out[256];
        scoreai_request_t rq = { .input = scene, .input_size = strlen(scene), .output = out,
                                 .output_capacity = sizeof(out) - 1, .flags = SCOREAI_F_PARTIAL_OK };
        scoreai_result_t r;
        int rc = scoreai_invoke(c, ls, &rq, &r);
        out[r.output_size] = '\0';
        printf("  %s", out);
        DEMO_EXPECT(rc == SCOREAI_EOK, "planner %s (%s): full plan, %u tokens in %.2f ms",
                    li.version, li.runtime, r.progress, demo_ms(r.latency_ns));
        uint64_t full = r.latency_ns ? r.latency_ns : 1000000;

        printf("\n3. planner, deadline at 50%% of that, partial answers allowed\n");
        int partial = 0;
        for (int attempt = 0; attempt < 3 && !partial; attempt++) {
            rq.deadline_ns = scoreai_clock_ns() + full / 2;
            rc = scoreai_invoke(c, ls, &rq, &r);
            out[r.output_size] = '\0';
            if (rc == SCOREAI_EPARTIAL) {
                partial = 1;
                printf("  %s ...\n", out);
                DEMO_EXPECT(1, "deadline %.2f ms: returned after %.2f ms with %u tokens of the plan",
                            demo_ms(full / 2), demo_ms(r.total_ns), r.progress);
            }
        }
        if (!partial) DEMO_EXPECT(0, "expected a partial plan, got %s", scoreai_strerror(rc));

        printf("\n4. same deadline without SCOREAI_F_PARTIAL_OK\n");
        rq.flags = 0;
        rq.deadline_ns = scoreai_clock_ns() + full / 2;
        rc = scoreai_invoke(c, ls, &rq, &r);
        DEMO_EXPECT(rc == SCOREAI_ETIMEOUT, "result: %s after %.2f ms", scoreai_strerror(rc),
                    demo_ms(r.total_ns));
    }

    /* 5. mock 2 s job, 200 ms deadline */
    printf("\n5. mock 2000 ms job, 200 ms deadline\n");
    scoreai_session_t ss;
    if (scoreai_load_dev(c, "aip-stub", "stub:2000", "stub-slow", SCOREAI_DOMAIN_SAFETY, &ss) == SCOREAI_EOK) {
        char out[128];
        scoreai_request_t rq = { .input = "x", .input_size = 1, .output = out,
                                 .output_capacity = sizeof(out),
                                 .deadline_ns = scoreai_deadline_from_ms(200) };
        scoreai_result_t r;
        int rc = scoreai_invoke(c, ss, &rq, &r);
        double t = demo_ms(r.total_ns);
        DEMO_EXPECT(rc == SCOREAI_ETIMEOUT && t < 260.0, "%s after %.1f ms (job cancelled, worker free)",
                    scoreai_strerror(rc), t);
    } else {
        printf("  (skipped: service not in developer mode)\n");
    }
    scoreai_close(c);
    return demo_done("demo_deadline");
}
