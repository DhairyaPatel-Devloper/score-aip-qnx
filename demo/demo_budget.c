/*
 * demo_budget.c - SCHED_SPORADIC keeps the LLM inside its CPU budget
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Planner clients keep the QM worker busy with language-model requests, and
 * the service measures the planner's CPU time with per-thread CPU clocks.
 *
 *   Phase 1: nothing else runs. The worker may use all the CPU it wants: once
 *            its budget is spent it only drops to its low priority.
 *   Phase 2: a CPU-bound hog thread at priority 5 runs on every CPU. A worker
 *            under SCHED_SPORADIC (on QNX: 20 ms per 100 ms at priority 10,
 *            then priority 2) now gets about its budget, no more and no less:
 *            the hogs cannot starve it and it cannot take more from them.
 *
 *   demo_budget [-t seconds per phase] [-n planners] [-d request_deadline_ms]
 *               [-H hog_prio] [-T tag]
 *
 * Each request has a 100 ms deadline with partial results allowed, so no
 * request runs for long and the CPU totals, which the service adds up per
 * finished request, follow the phases closely even on a slow target.
 *
 * On QNX the demo checks that the phase-2 share is close to the budget. On
 * Linux there is no sporadic budget: it reports what happened and checks
 * nothing (real-time hogs starve every ordinary thread there).
 */
#include "demo_common.h"

#include <stdatomic.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/syspage.h>
#endif

#define MAX_HOGS 64

static atomic_int g_stop_clients, g_stop_hogs, g_hogs_rt;
static int g_hog_prio = 5, g_deadline_ms = 100;

static void *client(void *arg)
{
    static const char *scenes[] = {
        "SCENE pedestrian 18m ego 42kmh wet\n", "SCENE truck 60m ego 110kmh icy\n",
        "SCENE car 34m right 100kmh dry\n", "SCENE cyclist 12m left 50kmh dry\n",
    };
    unsigned id = (unsigned)(uintptr_t)arg;
    scoreai_t c = demo_open();
    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "planner", NULL, NULL, 0, &s, &info) == SCOREAI_EOK) {
        char out[256];
        for (unsigned i = 0; !atomic_load(&g_stop_clients); i++) {
            const char *sc = scenes[(i + id) % 4];
            scoreai_request_t rq = { .input = sc, .input_size = strlen(sc), .output = out,
                                     .output_capacity = sizeof(out), .flags = SCOREAI_F_PARTIAL_OK,
                                     .deadline_ns = scoreai_deadline_from_ms((uint32_t)g_deadline_ms) };
            scoreai_result_t r;
            scoreai_invoke(c, s, &rq, &r);
        }
    }
    scoreai_close(c);
    return NULL;
}

static void *hog(void *arg)
{
    (void)arg;
    if (demo_set_prio(g_hog_prio) == 0) atomic_fetch_add(&g_hogs_rt, 1);
    volatile unsigned long spin = 0;
    while (!atomic_load_explicit(&g_stop_hogs, memory_order_relaxed)) spin++;
    return NULL;
}

static int ncpus(void)
{
#ifdef __QNX__
    return _syspage_ptr->num_cpu;
#else
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n > 0 ? (int)n : 1;
#endif
}

/* Total CPU time of every loaded planner version, from the service. */
static uint64_t planner_cpu_ns(scoreai_t c)
{
    uint64_t sum = 0;
    uint32_t count = 0;
    scoreai_model_stats_t st;
    for (uint32_t i = 0; scoreai_model_stats(c, i, &st, &count) == SCOREAI_EOK && i < count; i++)
        if (!strcmp(st.name, "planner")) sum += st.cpu_ns;
    return sum;
}

static double share_pct(uint64_t cpu0, uint64_t cpu1, uint64_t t0, uint64_t t1)
{
    return t1 > t0 ? 100.0 * (double)(cpu1 - cpu0) / (double)(t1 - t0) : 0.0;
}

int main(int argc, char **argv)
{
    int secs = 4, planners = 1, opt;
    const char *tag = "budget";
    while ((opt = getopt(argc, argv, "t:n:d:H:T:")) != -1) {
        switch (opt) {
        case 't': secs = atoi(optarg); break;
        case 'n': planners = atoi(optarg); break;
        case 'd': g_deadline_ms = atoi(optarg); break;
        case 'H': g_hog_prio = atoi(optarg); break;
        case 'T': tag = optarg; break;
        default:
            fprintf(stderr, "usage: demo_budget [-t seconds] [-n planners] [-d deadline_ms] [-H hog_prio] [-T tag]\n");
            return 2;
        }
    }
    if (secs < 1) secs = 1;
    if (planners < 1) planners = 1;
    if (planners > 8) planners = 8;
    if (g_deadline_ms < 10) g_deadline_ms = 10;

    scoreai_t c = demo_open();
    scoreai_status_t st;
    if (scoreai_status(c, &st) != SCOREAI_EOK) { fprintf(stderr, "status failed\n"); return 2; }
    int budget_ms = 0, period_ms = 0;
    const char *b = strstr(st.qm_sched, "budget ");
    int sporadic = strstr(st.qm_sched, "SCHED_SPORADIC") != NULL;
    if (!b || sscanf(b, "budget %d ms / %d ms", &budget_ms, &period_ms) != 2 || period_ms <= 0)
        budget_ms = period_ms = 0;
    double budget_pct = period_ms ? 100.0 * st.qm_workers * budget_ms / period_ms : 0.0;

    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "planner", NULL, NULL, 0, &s, &info) != SCOREAI_EOK) {
        printf("demo_budget needs the planner package installed; skipped\n");
        scoreai_close(c);
        return 0;
    }
    scoreai_unload(c, s);

    /* The main thread runs above the hogs, so it can always stop them. */
    int main_rt = demo_set_prio(g_hog_prio + 15) == 0;
    int n = ncpus();
    if (n > MAX_HOGS) n = MAX_HOGS;
    printf("QM scheduling: %s (%u worker%s)\n", st.qm_sched, st.qm_workers, st.qm_workers == 1 ? "" : "s");

    pthread_t cl[8], hg[MAX_HOGS];
    for (int i = 0; i < planners; i++) pthread_create(&cl[i], NULL, client, (void *)(uintptr_t)i);
    demo_sleep_ms(500);                                  /* clients connected, worker busy */

    uint64_t t0 = scoreai_clock_ns(), c0 = planner_cpu_ns(c);
    demo_sleep_ms((unsigned)secs * 1000);
    uint64_t t1 = scoreai_clock_ns(), c1 = planner_cpu_ns(c);
    double free_pct = share_pct(c0, c1, t0, t1);
    printf("phase 1, nothing else running: the planner used %.0f%% of one core\n", free_pct);

    for (int i = 0; i < n; i++) pthread_create(&hg[i], NULL, hog, NULL);
    demo_sleep_ms(300);                                  /* hogs running on every CPU */
    uint64_t t2 = scoreai_clock_ns(), c2 = planner_cpu_ns(c);
    demo_sleep_ms((unsigned)secs * 1000);
    uint64_t t3 = scoreai_clock_ns(), c3 = planner_cpu_ns(c);
    atomic_store(&g_stop_hogs, 1);
    for (int i = 0; i < n; i++) pthread_join(hg[i], NULL);
    int hogs_rt = atomic_load(&g_hogs_rt) == n;
    double hog_pct = share_pct(c2, c3, t2, t3);
    printf("phase 2, %d hog thread%s at priority %d%s on %d CPU%s: the planner used %.0f%% of one core",
           n, n == 1 ? "" : "s", g_hog_prio, hogs_rt ? "" : " (not real-time here)", n, n == 1 ? "" : "s",
           hog_pct);
    if (budget_pct > 0) printf(" (budget %.0f%%)", budget_pct);
    printf("\n");

    atomic_store(&g_stop_clients, 1);
    for (int i = 0; i < planners; i++) pthread_join(cl[i], NULL);

    printf("RESULT tag=%s os=%s demo=budget cpus=%d planners=%d hog_prio=%d hogs_rt=%d sporadic=%d "
           "budget_pct=%.1f free_pct=%.1f hogs_pct=%.1f\n",
           tag, st.os, n, planners, g_hog_prio, hogs_rt, sporadic, budget_pct, free_pct, hog_pct);
#ifdef __QNX__
    if (sporadic && budget_pct > 0 && main_rt && hogs_rt) {
        DEMO_EXPECT(hog_pct > 0.5 * budget_pct, "the hogs did not starve the LLM: %.0f%% of a core, budget %.0f%%",
                    hog_pct, budget_pct);
        DEMO_EXPECT(hog_pct < 1.6 * budget_pct, "the LLM stayed near its budget under the hogs: %.0f%%, budget %.0f%%",
                    hog_pct, budget_pct);
    } else {
        printf("no sporadic budget or no real-time priorities here; budget check skipped\n");
    }
#else
    (void)main_rt;
    printf("(Linux: no sporadic budget. Real-time hogs starve ordinary threads, the LLM included;\n"
           " on QNX the LLM's workers get their budget at priority 10 whatever runs at 5.)\n");
#endif
    scoreai_close(c);
    return demo_done("demo_budget");
}
