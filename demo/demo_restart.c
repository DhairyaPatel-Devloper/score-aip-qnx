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
 * Then it freezes the new service with SIGSTOP, the way a hang would. A
 * stopped process does not die, so only alive supervision can help: the
 * supervisor sees the heartbeat stop, kills the service after the hang limit
 * (SCOREAI_HANG_MS, default 500 ms) and starts another; the session answers
 * again and the black box reports "hung, no heartbeat for N ms".
 *
 *   demo_restart [-T tag]
 *
 * On QNX the kernel fails the dead server's pending messages at once and
 * drops its pathname, so the outage is the time to start a process and
 * attach /dev/score/aip again.
 *
 * A second thread keeps a planner request running when the service dies.
 * The new instance reads the dead one's black box (a shared-memory flight
 * recorder) and reports in `scoreai status` what was in flight and how it
 * died; the demo checks that report.
 */
#include "demo_common.h"

#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <unistd.h>

#define PERIOD_MS 5
#define DEADLINE_MS 10

/* Planner requests back to back on their own connection (one per thread on
 * Linux), so one is running when the service is killed. */
static atomic_int g_plan_state;      /* 0 idle, 1 running requests, 2 stopped */
static int g_plan_rc = 1;            /* the last request's result */

static void *planner_thread(void *arg)
{
    (void)arg;
    scoreai_t c;
    if (scoreai_open(&c, getenv("SCOREAI_PATH")) != SCOREAI_EOK) { atomic_store(&g_plan_state, 2); return NULL; }
    scoreai_session_t s;
    int pe = 0;
    if (scoreai_load(c, "planner", "^1.0.0", &s, NULL, &pe) != SCOREAI_EOK) {
        scoreai_close(c);
        atomic_store(&g_plan_state, 2);
        return NULL;
    }
    static const char scene[] = "SCENE pedestrian 30m ego 72kmh wet\n";   /* the planner's prompt format */
    char out[512];
    scoreai_request_t rq = { .input = scene, .input_size = sizeof(scene) - 1, .output = out,
                             .output_capacity = sizeof(out), .deadline_ns = scoreai_deadline_from_ms(4000),
                             .flags = SCOREAI_F_PARTIAL_OK };
    scoreai_result_t r;
    atomic_store(&g_plan_state, 1);
    for (int i = 0; i < 2000; i++) {                 /* at most ~1 minute */
        rq.deadline_ns = scoreai_deadline_from_ms(4000);
        g_plan_rc = scoreai_invoke(c, s, &rq, &r);
        if (g_plan_rc != SCOREAI_EOK && g_plan_rc != SCOREAI_EPARTIAL) break;   /* cut by the crash */
    }
    atomic_store(&g_plan_state, 2);
    scoreai_close(c);
    return NULL;
}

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

    pthread_t pt;
    int have_planner = pthread_create(&pt, NULL, planner_thread, NULL) == 0;
    for (int i = 0; have_planner && i < 200 && atomic_load(&g_plan_state) == 0; i++) demo_sleep_ms(5);
    int plan_running = have_planner && atomic_load(&g_plan_state) == 1;
    if (plan_running) {
        demo_sleep_ms(50);                                /* a few plans in */
        plan_running = atomic_load(&g_plan_state) == 1;
    }
    printf("planner requests %s when the service is killed\n", plan_running ? "running back to back" : "not running");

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
    if (have_planner) pthread_join(pt, NULL);
    printf("black box: %s\n", st2.last_crash[0] ? st2.last_crash : "(no report)");
    char dead[32];
    snprintf(dead, sizeof(dead), "pid %d ", old_pid);
    int bb_found = strncmp(st2.last_crash, dead, strlen(dead)) == 0;
    int bb_signal = strstr(st2.last_crash, "signal 9") != NULL;
    int bb_planner = strstr(st2.last_crash, "planner for pid") != NULL;
    int plan_cut = plan_running && g_plan_rc == SCOREAI_EUNAVAIL;
    unsigned after = 0;
    for (int i = 0; i < 40; i++) {
        rq.deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS);
        if (scoreai_invoke(c, s, &rq, &r) == SCOREAI_EOK) after++;
        demo_sleep_ms(PERIOD_MS);
    }

    /* Part two: a hang. Freeze the new service with SIGSTOP. It does not die,
     * so waitpid() never fires; only alive supervision (the supervisor's
     * heartbeat check, core/aip_heartbeat.h) can bring the session back. */
    int frozen_pid = st2.server_pid;
    uint32_t rc1 = scoreai_reconnects(c);
    unsigned h_late = 0, h_unavail = 0, h_other = 0;
    double hang_ms = -1;
    scoreai_status_t st3;
    memset(&st3, 0, sizeof(st3));
    uint64_t t_freeze = scoreai_clock_ns();
    int froze = frozen_pid > 0 && kill((pid_t)frozen_pid, SIGSTOP) == 0;
    if (froze) {
        printf("froze the service (pid %d) with SIGSTOP\n", frozen_pid);
        uint64_t t_back2 = 0;
        while (scoreai_clock_ns() - t_freeze < 10000000000ull) {  /* give up after 10 s */
            rq.deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS);
            int rc = scoreai_invoke(c, s, &rq, &r);
            if (rc == SCOREAI_EOK && scoreai_reconnects(c) > rc1) { t_back2 = scoreai_clock_ns(); break; }
            if (rc == SCOREAI_ETIMEOUT) h_late++;
            else if (rc == SCOREAI_EUNAVAIL) h_unavail++;
            else if (rc != SCOREAI_EOK) h_other++;
            demo_sleep_ms(PERIOD_MS);
        }
        if (!t_back2) kill((pid_t)frozen_pid, SIGCONT);  /* nothing noticed: do not leave it stopped */
        hang_ms = t_back2 ? demo_ms(t_back2 - t_freeze) : -1;
        scoreai_status(c, &st3);
        printf("back after %.1f ms: %u call%s timed out against the frozen service, %u failed fast once it was "
               "killed, %u other errors; new service pid %d\n", hang_ms, h_late, h_late == 1 ? "" : "s",
               h_unavail, h_other, st3.server_pid);
        printf("black box: %s\n", st3.last_crash[0] ? st3.last_crash : "(no report)");
    }
    int bb_hung = strstr(st3.last_crash, "no heartbeat") != NULL;

    printf("RESULT tag=%s os=%s demo=restart outage_ms=%.1f unavail=%u late=%u other=%u reconnects=%u "
           "old_pid=%d new_pid=%d ok_before=%u ok_after=%u blackbox=%d inflight_planner=%d hang_ms=%.1f "
           "hang_blackbox=%d\n",
           tag, st.os, outage_ms, unavail, late, other, scoreai_reconnects(c), old_pid, st2.server_pid, before,
           after, bb_found, bb_planner, hang_ms, bb_hung);
    DEMO_EXPECT(t_back != 0, "the same session handle answered again after the restart (%.1f ms)", outage_ms);
    DEMO_EXPECT(st2.server_pid != old_pid && st2.restarts == old_restarts + 1,
                "a new service process took over (pid %d, restart %u)", st2.server_pid, st2.restarts);
    DEMO_EXPECT(other == 0, "no call during the outage failed with anything but 'unavailable' or a timeout");
    DEMO_EXPECT(after == 40, "all 40 requests after the restart succeeded (%u)", after);
    DEMO_EXPECT(bb_found && bb_signal, "the new instance read the dead one's black box: killed by signal 9");
    if (plan_cut)
        DEMO_EXPECT(bb_planner, "the black box names the planner request that was in flight");
    DEMO_EXPECT(froze, "the service could be frozen with SIGSTOP");
    DEMO_EXPECT(hang_ms > 0, "a frozen service was noticed and replaced; the same session answered again "
                "after %.1f ms", hang_ms);
    DEMO_EXPECT(st3.server_pid != frozen_pid && st3.restarts == st2.restarts + 1,
                "a new service process took over from the frozen one (pid %d, restart %u)", st3.server_pid,
                st3.restarts);
    DEMO_EXPECT(h_other == 0, "no call during the hang failed with anything but a timeout or 'unavailable'");
    DEMO_EXPECT(bb_hung, "the new instance's black box says the old one hung (no heartbeat)");
    scoreai_close(c);
    return demo_done("demo_restart");
}
