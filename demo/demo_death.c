/*
 * demo_death.c - the safety loop learns at once that the AI service died
 * SPDX-License-Identifier: Apache-2.0
 *
 * A loop that only finds out about a dead service when its next call fails
 * has lost up to a whole period. QNX can tell it right away: a channel created
 * with _NTO_CHF_COID_DISCONNECT gets a _PULSE_CODE_COIDDEATH pulse for each of
 * the process's connections whose server channel is destroyed, with that
 * connection ID as the value. So the demo runs a 50 Hz perception loop that
 * waits for its next tick in MsgReceivePulse() on such a channel, kills the
 * service with SIGKILL between two ticks, and measures how soon the pulse
 * came, whether it named the library's own connection
 * (scoreai_connection_fd()), and how soon perception answered again (the -W
 * supervisor starts a new service; the library reconnects on the next call).
 *
 * On Linux the nearest equivalent is poll() on the connection's socket for
 * POLLHUP or POLLRDHUP, measured the same way.
 */
#include "demo_common.h"

#include <errno.h>
#include <signal.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/neutrino.h>
#else
#include <poll.h>
#endif

#define PERIOD_MS   20
#define DEADLINE_MS 10
#define KILL_AT     50          /* ticks: one second of normal driving first */

/* Wait for the next tick or for news of the service's death. 1 = it died. */
static int wait_tick(uint64_t until, int chid, int fd, int *value)
{
    uint64_t now = scoreai_clock_ns();
    if (now >= until) return 0;
#ifdef __QNX__
    (void)fd;
    uint64_t wait = until - now;
    struct sigevent unblock;
    SIGEV_UNBLOCK_INIT(&unblock);
    TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, &unblock, &wait, NULL);
    struct _pulse p;
    if (MsgReceivePulse(chid, &p, sizeof(p), NULL) == -1) return 0;     /* the tick (ETIMEDOUT) */
    if (p.code != _PULSE_CODE_COIDDEATH) return 0;
    *value = p.value.sival_int;
    return 1;
#else
    (void)chid;
    struct pollfd pf = { .fd = fd, .events = POLLRDHUP };
    int ms = (int)((until - now + 999999) / 1000000);
    if (fd < 0 || poll(&pf, 1, ms) <= 0) {
        demo_sleep_until(until);
        return 0;
    }
    if (!(pf.revents & (POLLRDHUP | POLLHUP | POLLERR))) return 0;
    *value = fd;
    return 1;
#endif
}

int main(int argc, char **argv)
{
    const char *tag = "death";
    int opt;
    while ((opt = getopt(argc, argv, "T:")) != -1) {
        if (opt == 'T') tag = optarg;
        else { fprintf(stderr, "usage: demo_death [-T tag]\n"); return 2; }
    }
    scoreai_t c = demo_open();
    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "perception", NULL, NULL, 0, &s, &info) != SCOREAI_EOK) {
        printf("demo_death needs the perception package installed; skipped\n");
        return 0;
    }
    scoreai_status_t st;
    memset(&st, 0, sizeof(st));
    if (scoreai_status(c, &st) != SCOREAI_EOK || !st.supervised) {
        printf("demo_death kills the service, so it needs one started with score-aip -W; skipped\n");
        return 0;
    }
    int chid = -1;
#ifdef __QNX__
    chid = ChannelCreate(_NTO_CHF_COID_DISCONNECT);
    if (chid == -1) { perror("ChannelCreate(_NTO_CHF_COID_DISCONNECT)"); return 2; }
    const char *how = "a _PULSE_CODE_COIDDEATH pulse";
#else
    const char *how = "POLLHUP on its socket";
#endif
    demo_set_prio(30);
    float scan[65], out[4];
    demo_scan(scan, 30.0, 15.0);
    scoreai_request_t rq = { .input = scan, .input_size = sizeof(scan), .output = out,
                             .output_capacity = sizeof(out) };
    scoreai_result_t r;
    int fd = scoreai_connection_fd(c), victim = st.server_pid, value = -1;
    unsigned ticks = 0, ok_before = 0, failsafe = 0;
    uint64_t t_kill = 0, t_notice = 0, t_back = 0, next = scoreai_clock_ns();
    while (ticks < KILL_AT + 250) {                  /* at most 5 s after the kill */
        next += (uint64_t)PERIOD_MS * 1000000ull;
        ticks++;
        rq.deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS);
        int rc = scoreai_invoke(c, s, &rq, &r);
        if (rc == SCOREAI_EOK && !t_kill) ok_before++;
        if (t_kill && rc != SCOREAI_EOK) failsafe++;  /* the loop would brake gently here */
        if (t_kill && rc == SCOREAI_EOK) { t_back = scoreai_clock_ns(); break; }
        if (ticks == KILL_AT) {
            fd = scoreai_connection_fd(c);          /* the connection that is about to die */
            t_kill = scoreai_clock_ns();
            if (kill((pid_t)victim, SIGKILL) != 0) { perror("kill"); break; }
        }
        /* until the next tick, wait for news of a death; once it came (or if
         * the service died on its own), just sleep: a dead socket polls ready */
        int v;
        while (!t_notice && scoreai_clock_ns() < next) {
            if (!wait_tick(next, chid, fd, &v)) continue;
            if (!t_kill) break;
            t_notice = scoreai_clock_ns();
            value = v;
        }
        demo_sleep_until(next);
    }
#ifdef __QNX__
    ChannelDestroy(chid);
#endif
    double notice_ms = t_notice ? demo_ms(t_notice - t_kill) : -1;
    double back_ms = t_back ? demo_ms(t_back - t_kill) : -1;
    printf("killed the service (pid %d) between two 20 ms ticks; the loop was told by %s %.3f ms later%s\n",
           victim, how, notice_ms, value == fd ? ", naming the library's own connection" : "");
    printf("perception answered again %.1f ms after the kill; %u tick%s ran the fail-safe meanwhile\n",
           back_ms, failsafe, failsafe == 1 ? "" : "s");
    printf("RESULT tag=%s os=%s demo=death notice_ms=%.3f named=%d back_ms=%.1f failsafe_ticks=%u ok_before=%u\n",
           tag, st.os, notice_ms, value == fd, back_ms, failsafe, ok_before);
    DEMO_EXPECT(ok_before >= KILL_AT - 2, "perception answered before the kill (%u of %d ticks)", ok_before, KILL_AT);
    DEMO_EXPECT(t_notice != 0 && notice_ms < 100.0, "the death was noticed before the next tick was even due "
                "(%.3f ms, by %s)", notice_ms, how);
    DEMO_EXPECT(value == fd, "the notice named the connection to the service (%d)", value);
    DEMO_EXPECT(t_back != 0, "perception answered again after the supervisor's restart (%.1f ms)", back_ms);
    scoreai_close(c);
    return demo_done("demo_death");
}
