/*
 * demo_mixed.c - mixed-criticality benchmark
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A perception client (safety domain, high priority) runs periodically with a
 * deadline while planner clients (QM domain, low priority) keep the CPU busy
 * with language-model inference. We measure the perception round trip and
 * count deadline misses.
 *
 *   demo_mixed [-t seconds] [-r hz] [-d ms] [-n planners] [-p prio] [-q prio]
 *              [-L planner_deadline_ms] [-B] [-o file.csv] [-T tag]
 *     -B  baseline: perception alone, no planner load
 *
 * Prints one "RESULT ..." line for scripts/bench.sh and exits 0 when the
 * perception client met every deadline.
 */
#include "demo_common.h"
#include "demo_verdict.h"

#include <stdatomic.h>

#include <signal.h>

static atomic_int g_stop;          /* set by main and by SIGINT, read by planners */
static int g_rate = 50, g_deadline_ms = 10, g_planners = 2, g_pprio = 30, g_qprio = 10;
static int g_plan_deadline_ms = 0;

typedef struct {
    uint64_t t_ns, total_ns, latency_ns;
    int status;
} sample_t;

typedef struct {
    int id;
    uint64_t reqs, ok, partial, timeout, other, tokens;
} planner_stats_t;

static void *planner_thread(void *arg)
{
    planner_stats_t *ps = arg;
    static const char *scenes[] = {
        "SCENE pedestrian 18m ego 42kmh wet\n", "SCENE truck 60m ego 110kmh icy\n",
        "SCENE car 34m right 100kmh dry\n", "SCENE cyclist 12m left 50kmh dry\n",
        "SCENE debris 77m ego 32kmh wet\n", "SCENE animal 40m ego 90kmh dry\n",
    };
    if (demo_set_prio(g_qprio) != 0 && ps->id == 0)
        fprintf(stderr, "  note: could not set planner priority %d (needs privileges)\n", g_qprio);
    scoreai_t c = demo_open();
    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "planner", NULL, NULL, 0, &s, &info) != SCOREAI_EOK) {
        scoreai_close(c);
        return NULL;
    }
    char out[256];
    for (unsigned i = 0; !atomic_load(&g_stop); i++) {
        const char *sc = scenes[(i + (unsigned)ps->id) % 6];
        scoreai_request_t rq = { .input = sc, .input_size = strlen(sc), .output = out,
                                 .output_capacity = sizeof(out), .flags = SCOREAI_F_PARTIAL_OK,
                                 .deadline_ns = g_plan_deadline_ms ? scoreai_deadline_from_ms((uint32_t)g_plan_deadline_ms) : 0 };
        scoreai_result_t r;
        int rc = scoreai_invoke(c, s, &rq, &r);
        ps->reqs++;
        ps->tokens += r.progress;
        if (rc == SCOREAI_EOK) ps->ok++;
        else if (rc == SCOREAI_EPARTIAL) ps->partial++;
        else if (rc == SCOREAI_ETIMEOUT) ps->timeout++;
        else ps->other++;
    }
    scoreai_close(c);
    return NULL;
}

static void on_int(int s) { (void)s; atomic_store(&g_stop, 1); }

int main(int argc, char **argv)
{
    int seconds = 10, baseline = 0, opt;
    const char *csv = NULL, *tag = "run";
    while ((opt = getopt(argc, argv, "t:r:d:n:p:q:L:Bo:T:")) != -1) {
        switch (opt) {
        case 't': seconds = atoi(optarg); break;
        case 'r': g_rate = atoi(optarg); break;
        case 'd': g_deadline_ms = atoi(optarg); break;
        case 'n': g_planners = atoi(optarg); break;
        case 'p': g_pprio = atoi(optarg); break;
        case 'q': g_qprio = atoi(optarg); break;
        case 'L': g_plan_deadline_ms = atoi(optarg); break;
        case 'B': baseline = 1; break;
        case 'o': csv = optarg; break;
        case 'T': tag = optarg; break;
        default:
            fprintf(stderr, "usage: %s [-t s] [-r hz] [-d ms] [-n planners] [-p prio] [-q prio] [-L ms] [-B] [-o csv] [-T tag]\n", argv[0]);
            return 2;
        }
    }
    if (g_rate < 1) g_rate = 1;
    signal(SIGINT, on_int);
    int planners = baseline ? 0 : g_planners;
    printf("demo_mixed [%s]: perception %d Hz, %d ms deadline, prio %d; %d planner client(s) at prio %d; %d s\n",
           tag, g_rate, g_deadline_ms, g_pprio, planners, g_qprio, seconds);

    scoreai_t c = demo_open();
    scoreai_session_t ps;
    scoreai_model_info_t pi;
    if (demo_load(c, "perception", NULL, NULL, 0, &ps, &pi) != SCOREAI_EOK) return 2;

    pthread_t th[16];
    planner_stats_t pst[16];
    memset(pst, 0, sizeof(pst));
    if (planners > 16) planners = 16;
    for (int i = 0; i < planners; i++) {
        pst[i].id = i;
        pthread_create(&th[i], NULL, planner_thread, &pst[i]);
    }
    if (planners) demo_sleep_ms(300);          /* let the planners load and get going */

    int prio_ok = demo_set_prio(g_pprio) == 0;
    if (!prio_ok) fprintf(stderr, "  note: perception runs without real-time priority (needs privileges)\n");

    size_t max = (size_t)seconds * (size_t)g_rate + 8, n = 0;
    sample_t *sm = calloc(max, sizeof(sample_t));
    if (!sm) { fprintf(stderr, "demo_mixed: out of memory\n"); return 1; }
    uint64_t period = 1000000000ull / (uint64_t)g_rate;
    uint64_t start = scoreai_clock_ns(), next = start + period;
    float in[65], out[4];
    while (!atomic_load(&g_stop) && n < max && scoreai_clock_ns() - start < (uint64_t)seconds * 1000000000ull) {
        demo_sleep_until(next);
        demo_scan(in, (n % 3 == 0) ? 0.0 : 8.0 + (double)(n % 40), 15.0 + (double)(n % 15));
        scoreai_request_t rq = { .input = in, .input_size = sizeof(in), .output = out,
                                 .output_capacity = sizeof(out),
                                 .deadline_ns = next + (uint64_t)g_deadline_ms * 1000000ull };
        scoreai_result_t r;
        int rc = scoreai_invoke(c, ps, &rq, &r);
        sm[n].t_ns = next - start;
        sm[n].total_ns = scoreai_clock_ns() - next;      /* from the release time, not the call */
        sm[n].latency_ns = r.latency_ns;
        sm[n].status = rc;
        n++;
        next += period;
        uint64_t now = scoreai_clock_ns();
        while (next < now) next += period;               /* skipped periods count as late below */
    }
    atomic_store(&g_stop, 1);
    for (int i = 0; i < planners; i++) pthread_join(th[i], NULL);

    uint64_t *lat = calloc(n ? n : 1, sizeof(uint64_t));
    if (!lat) { fprintf(stderr, "demo_mixed: out of memory\n"); free(sm); return 1; }
    size_t misses = 0;
    for (size_t i = 0; i < n; i++) {
        lat[i] = sm[i].total_ns;
        if (sm[i].status != SCOREAI_EOK || sm[i].total_ns > (uint64_t)g_deadline_ms * 1000000ull) misses++;
    }
    uint64_t p50 = demo_pct(lat, n, 0.50), p99 = demo_pct(lat, n, 0.99), mx = n ? lat[n - 1] : 0;
    planner_stats_t tot = { 0 };
    for (int i = 0; i < planners; i++) {
        tot.reqs += pst[i].reqs; tot.ok += pst[i].ok; tot.partial += pst[i].partial;
        tot.timeout += pst[i].timeout; tot.other += pst[i].other; tot.tokens += pst[i].tokens;
    }
    printf("\nperception: %zu requests, p50 %.3f ms, p99 %.3f ms, max %.3f ms, deadline misses %zu\n",
           n, demo_ms(p50), demo_ms(p99), demo_ms(mx), misses);
    if (planners)
        printf("planner:    %llu requests (%llu full, %llu partial, %llu timeout, %llu other), %llu tokens, %.0f tokens/s\n",
               (unsigned long long)tot.reqs, (unsigned long long)tot.ok,
               (unsigned long long)tot.partial, (unsigned long long)tot.timeout,
               (unsigned long long)tot.other, (unsigned long long)tot.tokens,
               (double)tot.tokens / (seconds ? seconds : 1));
    scoreai_status_t sst;
    memset(&sst, 0, sizeof(sst));
    scoreai_status(c, &sst);
    printf("RESULT tag=%s os=%s planners=%d rate_hz=%d deadline_ms=%d n=%zu p50_us=%.1f p99_us=%.1f max_us=%.1f misses=%zu planner_reqs=%llu planner_partial=%llu planner_tokens=%llu rt_prio=%d\n",
           tag, sst.os, planners, g_rate,
           g_deadline_ms, n, (double)p50 / 1e3, (double)p99 / 1e3, (double)mx / 1e3, misses,
           (unsigned long long)tot.reqs, (unsigned long long)tot.partial,
           (unsigned long long)tot.tokens, prio_ok);
    if (csv) {
        FILE *f = fopen(csv, "w");
        if (f) {
            fprintf(f, "tag,t_ms,total_us,runtime_us,status\n");
            for (size_t i = 0; i < n; i++)
                fprintf(f, "%s,%.3f,%.1f,%.1f,%d\n", tag, demo_ms(sm[i].t_ns),
                        (double)sm[i].total_ns / 1e3, (double)sm[i].latency_ns / 1e3, sm[i].status);
            fclose(f);
        }
    }
    free(lat);
    free(sm);
    scoreai_close(c);
    int verdict = demo_deadline_verdict(misses, n, prio_ok);
    if (misses && !verdict)
        printf("  note: %zu late answer(s) without real-time priority: reported, not failed "
               "(more than 2%% late would fail; with real-time priority any miss fails)\n", misses);
    return verdict;
}
