/*
 * demo_restart.c - kill the AI service mid-use; the client carries on
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Needs a supervised service (score-aip -W). The demo loads the signed
 * perception model, runs it at 200 Hz, then kills the service with SIGKILL,
 * the way a crash would. It keeps calling with the same session handle:
 * calls fail fast with SCOREAI_EUNAVAIL while the service is away (what a
 * safety loop would answer with its fail-safe), then the supervisor's new
 * service is back, the library reopens it and restores the session from the
 * verified store, and answers resume. It reports how long the outage lasted.
 *
 *   demo_restart [-T tag]
 *
 * On QNX the kernel fails the dead server's pending messages at once and
 * drops its pathname, so the outage is the time to start a process and
 * attach /dev/score/aip again.
 */
#include "demo_common.h"

#include <signal.h>
#include <unistd.h>

#define PERIOD_MS 5
#define DEADLINE_MS 10

int main(int argc, char **argv)
{
    const char *tag = "restart";
    int opt;
    while ((opt = getopt(argc, argv, "T:")) != -1) {
        if (opt == 'T') tag = optarg;
        else { fprintf(stderr, "usage: demo_restart [-T tag]\n"); return 2; }
    }
    scoreai_t c = demo_open();
    scoreai_status_t st;
    if (scoreai_status(c, &st) != SCOREAI_EOK) { fprintf(stderr, "status failed\n"); return 2; }
    if (!st.supervised) {
        printf("demo_restart needs a supervised service (score-aip -W); skipped\n");
        scoreai_close(c);
        return 0;
    }
    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "perception", NULL, NULL, 0, &s, &info) != SCOREAI_EOK) {
        printf("demo_restart needs the perception package installed; skipped\n");
        scoreai_close(c);
        return 0;
    }
    demo_set_prio(30);
    float x[65], y[4];
    demo_scan(x, 25.0, 20.0);
    scoreai_request_t rq = { .input = x, .input_size = sizeof(x), .output = y, .output_capacity = sizeof(y) };
    scoreai_result_t r;
    unsigned before = 0;
    for (int i = 0; i < 40; i++) {                       /* warm: 200 ms of normal answers */
        rq.deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS);
        if (scoreai_invoke(c, s, &rq, &r) == SCOREAI_EOK) before++;
        demo_sleep_ms(PERIOD_MS);
    }
    int old_pid = st.server_pid;
    uint32_t old_restarts = st.restarts;
    printf("perception %s answering from service pid %d: %u/40 ok\n", info.version, old_pid, before);

    uint64_t t_kill = scoreai_clock_ns();
    if (kill((pid_t)old_pid, SIGKILL) != 0) {
        perror("kill");
        scoreai_close(c);
        return 2;
    }
    printf("killed the service with SIGKILL\n");
    /* A signal is not instant: the old service may answer once more before
     * it dies. Only an answer after the library reconnected counts. */
    unsigned unavail = 0, late = 0, other = 0, early = 0;
    uint32_t rc0 = scoreai_reconnects(c);
    uint64_t t_back = 0;
    while (scoreai_clock_ns() - t_kill < 5000000000ull) {  /* give up after 5 s */
        rq.deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS);
        int rc = scoreai_invoke(c, s, &rq, &r);
        if (rc == SCOREAI_EOK && scoreai_reconnects(c) > rc0) { t_back = scoreai_clock_ns(); break; }
        if (rc == SCOREAI_EOK) early++;
        else if (rc == SCOREAI_EUNAVAIL) unavail++;
        else if (rc == SCOREAI_ETIMEOUT) late++;
        else other++;
        demo_sleep_ms(PERIOD_MS);
    }
    double outage_ms = t_back ? demo_ms(t_back - t_kill) : -1;
    scoreai_status_t st2;
    memset(&st2, 0, sizeof(st2));
    scoreai_status(c, &st2);
    printf("back after %.1f ms: %u call%s failed fast with \"%s\", %u timed out, %u other errors"
           " (%u answered by the old service before it died)\n", outage_ms, unavail, unavail == 1 ? "" : "s",
           scoreai_strerror(SCOREAI_EUNAVAIL), late, other, early);
    printf("new service pid %d, restarts %u, this connection reconnected %u time%s\n", st2.server_pid,
           st2.restarts, scoreai_reconnects(c), scoreai_reconnects(c) == 1 ? "" : "s");
    unsigned after = 0;
    for (int i = 0; i < 40; i++) {
        rq.deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS);
        if (scoreai_invoke(c, s, &rq, &r) == SCOREAI_EOK) after++;
        demo_sleep_ms(PERIOD_MS);
    }
    printf("RESULT tag=%s os=%s demo=restart outage_ms=%.1f unavail=%u late=%u other=%u reconnects=%u "
           "old_pid=%d new_pid=%d ok_before=%u ok_after=%u\n",
           tag, st.os, outage_ms, unavail, late, other, scoreai_reconnects(c), old_pid, st2.server_pid, before, after);
    DEMO_EXPECT(t_back != 0, "the same session handle answered again after the restart (%.1f ms)", outage_ms);
    DEMO_EXPECT(st2.server_pid != old_pid && st2.restarts == old_restarts + 1,
                "a new service process took over (pid %d, restart %u)", st2.server_pid, st2.restarts);
    DEMO_EXPECT(other == 0, "no call during the outage failed with anything but 'unavailable' or a timeout");
    DEMO_EXPECT(after == 40, "all 40 requests after the restart succeeded (%u)", after);
    scoreai_close(c);
    return demo_done("demo_restart");
}
