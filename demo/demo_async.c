/*
 * demo_async.c - one thread: a 50 Hz safety loop and LLM answers by pulse
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The usual QNX shape for an ECU application is one thread blocked in
 * MsgReceive on its own channel, woken by whatever happens next. Here that
 * single thread runs the perception model every 20 ms (a synchronous safety
 * request with a 10 ms deadline) and keeps two language-model requests in
 * flight at all times without ever waiting for them:
 *
 *   scoreai_invoke_async()  returns a ticket at once;
 *   the service sends a pulse to our channel when the request ends, with the
 *   ticket as the pulse value (an updateable event);
 *   scoreai_collect()       then fetches the plan, and the next one starts.
 *
 * The pulse is a secure event: the library registers it for the service's
 * connection (MsgRegisterEvent), so no other server can send it to us. The
 * channel has _NTO_CHF_FIXED_PRIORITY: a pulse sent by an LLM worker that
 * has used up its budget (priority 2) must not drag this priority-30 safety
 * loop down to 2 when it receives it.
 * Between ticks the thread sleeps in MsgReceivePulse() with a kernel timeout
 * set to the next tick (TimerTimeout(_NTO_TIMEOUT_RECEIVE)).
 *
 *   demo_async [-t seconds] [-T tag]
 *
 * QNX only: on Linux it says so and exits 0.
 */
#include "demo_common.h"

#include <unistd.h>

#ifdef __QNX__
#include <errno.h>
#include <sys/neutrino.h>

#define PULSE_LLM   5
#define TICK_NS     20000000ull
#define DEADLINE_MS 10
#define SESSIONS    2

static const char *k_scenes[] = {
    "SCENE pedestrian 18m ego 42kmh wet\n", "SCENE truck 60m ego 110kmh icy\n",
    "SCENE car 34m right 100kmh dry\n", "SCENE cyclist 12m left 50kmh dry\n",
};
#endif

int main(int argc, char **argv)
{
    int secs = 6, opt;
    const char *tag = "async";
    while ((opt = getopt(argc, argv, "t:T:")) != -1) {
        if (opt == 't') secs = atoi(optarg);
        else if (opt == 'T') tag = optarg;
        else { fprintf(stderr, "usage: demo_async [-t seconds] [-T tag]\n"); return 2; }
    }
#ifndef __QNX__
    (void)secs;
    (void)tag;
    printf("demo_async uses QNX pulses and secure events (MsgRegisterEvent); QNX only, skipped\n");
    return 0;
#else
    if (secs < 2) secs = 2;
    scoreai_t c = demo_open();
    scoreai_session_t perc, plan[SESSIONS];
    scoreai_model_info_t info;
    if (demo_load(c, "perception", NULL, NULL, 0, &perc, &info) != SCOREAI_EOK) {
        printf("demo_async needs the perception and planner packages installed; skipped\n");
        return 0;
    }
    for (int i = 0; i < SESSIONS; i++)
        if (demo_load(c, "planner", NULL, NULL, 0, &plan[i], &info) != SCOREAI_EOK) {
            printf("demo_async needs the planner package installed; skipped\n");
            return 0;
        }
    int prio_ok = demo_set_prio(30) == 0;

    int chid = ChannelCreate(_NTO_CHF_FIXED_PRIORITY);
    int coid = chid == -1 ? -1 : ConnectAttach(0, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1) { perror("channel"); return 2; }
    struct sigevent ev;
    SIGEV_PULSE_INIT(&ev, coid, prio_ok ? 30 : 10, PULSE_LLM, 0);
    SIGEV_MAKE_UPDATEABLE(&ev);            /* the service puts the ticket in the value */

    char out[SESSIONS][256];
    uint32_t ticket[SESSIONS] = { 0 };
    unsigned started = 0, collected = 0, pulses = 0, stray = 0, async_err = 0, scene = 0;
    for (int i = 0; i < SESSIONS; i++) {
        scoreai_request_t rq = { .input = k_scenes[scene % 4], .input_size = strlen(k_scenes[scene % 4]),
                                 .output = out[i], .output_capacity = sizeof(out[i]) };
        scene++;
        int rc = scoreai_invoke_async(c, plan[i], &rq, &ev, &ticket[i]);
        if (rc != SCOREAI_EOK) {
            printf("scoreai_invoke_async: %s\n", scoreai_strerror(rc));
            return 1;
        }
        started++;
    }

    float x[65], y[4];
    demo_scan(x, 30.0, 20.0);
    unsigned ticks = 0, misses = 0;
    int prio_lo = 1000, prio_hi = -1;          /* priorities the safety requests ran at */
    uint64_t late_max = 0, t_end = scoreai_clock_ns() + (uint64_t)secs * 1000000000ull;
    uint64_t next = scoreai_clock_ns() + TICK_NS;
    char last_plan[128] = "";
    while (scoreai_clock_ns() < t_end) {
        uint64_t now = scoreai_clock_ns();
        if (now >= next) {                         /* the safety tick */
            uint64_t late = now - next;
            if (late > late_max) late_max = late;
            next += TICK_NS;
            scoreai_request_t rq = { .input = x, .input_size = sizeof(x), .output = y,
                                     .output_capacity = sizeof(y),
                                     .deadline_ns = scoreai_deadline_from_ms(DEADLINE_MS) };
            scoreai_result_t r;
            int rc = scoreai_invoke(c, perc, &rq, &r);
            ticks++;
            if (rc != SCOREAI_EOK || r.total_ns > DEADLINE_MS * 1000000ull) misses++;
            if (rc == SCOREAI_EOK) {
                if (r.served_prio < prio_lo) prio_lo = r.served_prio;
                if (r.served_prio > prio_hi) prio_hi = r.served_prio;
            }
            continue;
        }
        uint64_t wait = next - now;               /* sleep until a pulse or the next tick */
        struct sigevent unblock;
        SIGEV_UNBLOCK_INIT(&unblock);
        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_RECEIVE, &unblock, &wait, NULL);
        struct _pulse p;
        if (MsgReceivePulse(chid, &p, sizeof(p), NULL) == -1) {
            if (errno == ETIMEDOUT || errno == EINTR) continue;
            perror("MsgReceivePulse");
            break;
        }
        if (p.code != PULSE_LLM) continue;
        pulses++;
        int i = 0;
        while (i < SESSIONS && ticket[i] != (uint32_t)p.value.sival_int) i++;
        if (i == SESSIONS) { stray++; continue; }
        scoreai_result_t r;
        int rc = scoreai_collect(c, ticket[i], out[i], sizeof(out[i]) - 1, &r);
        if (rc == SCOREAI_EOK || rc == SCOREAI_EPARTIAL) {
            collected++;
            out[i][r.output_size] = '\0';
            snprintf(last_plan, sizeof(last_plan), "%s", out[i]);
        } else {
            async_err++;
        }
        scoreai_request_t rq = { .input = k_scenes[scene % 4], .input_size = strlen(k_scenes[scene % 4]),
                                 .output = out[i], .output_capacity = sizeof(out[i]) };
        scene++;
        if (scoreai_invoke_async(c, plan[i], &rq, &ev, &ticket[i]) == SCOREAI_EOK) started++;
        else ticket[i] = 0;
    }
    for (char *s = last_plan; *s; s++) if (*s == '\n') *s = '\0';
    printf("one thread, %d s: %u perception ticks (%u missed, latest wake-up %.3f ms late), "
           "%u plans by pulse (%u started)\n", secs, ticks, misses, demo_ms(late_max), collected, started);
    printf("last plan: %s\n", last_plan);
    printf("the safety requests ran inside the service at priority %d to %d\n", prio_lo, prio_hi);
    printf("RESULT tag=%s os=qnx demo=async seconds=%d ticks=%u misses=%u late_max_us=%.1f plans=%u started=%u "
           "pulses=%u stray=%u errors=%u rt_prio=%d\n", tag, secs, ticks, misses, (double)late_max / 1e3, collected,
           started, pulses, stray, async_err, prio_ok);
    DEMO_EXPECT(collected >= 2, "language-model answers arrived as pulses and were collected (%u)", collected);
    DEMO_EXPECT(stray == 0 && async_err == 0, "every pulse carried a ticket we had started, and collected");
    DEMO_EXPECT(ticks >= (unsigned)secs * 45, "the same thread kept its 50 Hz safety loop (%u ticks)", ticks);
    DEMO_EXPECT(misses == 0, "no perception deadline missed while the LLM answers arrived (%u)", misses);
    if (prio_ok)
        DEMO_EXPECT(prio_lo == 30 && prio_hi == 30,
                    "every safety request ran at 30, whatever priority the pulses came at (%d..%d)", prio_lo, prio_hi);
    scoreai_close(c);
    ConnectDetach(coid);
    ChannelDestroy(chid);
    return demo_done("demo_async");
#endif
}
