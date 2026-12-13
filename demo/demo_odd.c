/*
 * demo_odd.c - the perception model knows when an input is outside what it was trained on
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The perception package carries an operating-domain monitor, signed with
 * the model (monitor/domain.aipm): the bounds of every input in the training
 * data and a small novelty network. The service checks each request before
 * the model runs and returns the verdict with the answer.
 *
 *   1. six real scans from the training generator (demo/odd_scans.h): one
 *      from the training distribution, four from conditions the model never
 *      saw, and walls in a tunnel, the case the monitor does not catch; for
 *      each, the true label, the model's answer and the monitor's verdict,
 *      which must match the one computed offline from the same file
 *   2. the same out-of-domain scan with SCOREAI_F_IN_DOMAIN: refused
 *      (SCOREAI_EDOMAIN) before the model runs, so no answer can be misused
 *   3. the model's counters in the service
 *   4. with -P <packages dir>: the gap closed. perception 1.1.0, trained down
 *      to standstill, is installed through the signed lifecycle (verify
 *      checks its monitor, the timing admission times model + monitor); the
 *      creeping scan is now inside the trained domain and answered right;
 *      a rollback returns 1.0.0, which flags it again
 */
#include <math.h>
#include <unistd.h>

#include "demo_common.h"
#include "odd_scans.h"

#define N_SCANS (sizeof(odd_scans) / sizeof(odd_scans[0]))

/* One scan through the current perception session: verdict and answer. */
static int ask(scoreai_t c, scoreai_session_t s, const odd_scan_t *k, int *cls, scoreai_result_t *r)
{
    float out[4] = { 0 };
    scoreai_request_t rq = { .input = k->x, .input_size = sizeof(k->x), .output = out,
                             .output_capacity = sizeof(out), .deadline_ns = scoreai_deadline_from_ms(20) };
    int rc = scoreai_invoke(c, s, &rq, r);
    *cls = rc == SCOREAI_EOK ? demo_argmax4(out) : -1;
    return rc;
}

int main(int argc, char **argv)
{
    const char *pkgs = NULL;
    int opt;
    while ((opt = getopt(argc, argv, "P:")) != -1)
        if (opt == 'P') pkgs = optarg;
    scoreai_t c = demo_open();
    scoreai_status_t st;
    scoreai_status(c, &st);
    scoreai_session_t s;
    scoreai_model_info_t info;
    if (demo_load(c, "perception", NULL, NULL, 0, &s, &info) != SCOREAI_EOK) return 2;
    printf("score-aip on %s: perception %s, %s\n\n", st.os, info.version, info.runtime);

    printf("1. six scans, each with one condition changed (true label from the generator)\n\n");
    printf("   %-38s %-8s %-12s %s\n", "condition", "truth", "model", "monitor");
    int agree = 0, flagged = 0, wrong_flagged = 0, wrong = 0, clean_ok = 0;
    double worst_us = 0;
    for (size_t i = 0; i < N_SCANS; i++) {
        const odd_scan_t *k = &odd_scans[i];
        float out[4];
        scoreai_request_t rq = { .input = k->x, .input_size = sizeof(k->x), .output = out,
                                 .output_capacity = sizeof(out), .deadline_ns = scoreai_deadline_from_ms(20) };
        scoreai_result_t r;
        int rc = scoreai_invoke(c, s, &rq, &r);
        int cls = rc == SCOREAI_EOK ? demo_argmax4(out) : -1;
        int out_of = (r.monitor & (SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL)) != 0;
        int want_out = k->bounds || k->novelty > 1.0f;
        printf("   %-38s %-8s %-12s %s%s%s\n", k->label, demo_classes[k->truth], cls >= 0 ? demo_classes[cls] : "-",
               !(r.monitor & SCOREAI_MON_CHECKED) ? "not checked" : out_of ? "OUTSIDE: " : "inside",
               out_of ? r.monitor_detail : "", out_of ? "" : "");
        if ((r.monitor & SCOREAI_MON_CHECKED) && out_of == want_out &&
            fabsf(r.novelty - k->novelty) <= 1e-3f * fmaxf(1.0f, k->novelty))
            agree++;
        if (rc == SCOREAI_EOK && cls != k->truth) {
            wrong++;
            if (out_of) wrong_flagged++;
        }
        if (out_of) flagged++;
        if (i == 0 && rc == SCOREAI_EOK && !out_of) clean_ok = 1;
        if (demo_ms(r.latency_ns) * 1000 > worst_us) worst_us = demo_ms(r.latency_ns) * 1000;
    }
    printf("\n");
    DEMO_EXPECT(agree == (int)N_SCANS, "the service's verdict matches the offline one for all %d scans (%d/%d)",
                (int)N_SCANS, agree, (int)N_SCANS);
    DEMO_EXPECT(clean_ok, "the scan from the training distribution is answered and not flagged");
    printf("  the model was wrong on %d of %d scans; the monitor flagged %d of those %d\n", wrong,
           (int)N_SCANS, wrong_flagged, wrong);
    printf("  (tunnel walls: every value is inside the trained range and the novelty network\n"
           "   reconstructs them well, so the monitor does not see them; models/src/perception-1.0.0/\n"
           "   monitor.json has the rates over 5,000 scans per condition)\n\n");

    printf("2. the motorway scan again, asking for the trained domain only (SCOREAI_F_IN_DOMAIN)\n");
    float out[4] = { 0 };
    scoreai_request_t rq = { .input = odd_scans[1].x, .input_size = sizeof(odd_scans[1].x), .output = out,
                             .output_capacity = sizeof(out), .deadline_ns = scoreai_deadline_from_ms(20),
                             .flags = SCOREAI_F_IN_DOMAIN };
    scoreai_result_t r;
    int rc = scoreai_invoke(c, s, &rq, &r);
    DEMO_EXPECT(rc == SCOREAI_EDOMAIN, "refused: %s (%s)", scoreai_strerror(rc), r.monitor_detail);
    DEMO_EXPECT(r.output_size == 0 && r.served_prio == -1, "no answer: the model did not run");
    rq.input = odd_scans[0].x;
    rc = scoreai_invoke(c, s, &rq, &r);
    DEMO_EXPECT(rc == SCOREAI_EOK && r.output_size == sizeof(out), "the in-domain scan is answered: %s",
                rc == SCOREAI_EOK ? demo_classes[demo_argmax4(out)] : scoreai_strerror(rc));

    printf("\n3. what the service counted for perception\n");
    scoreai_model_stats_t ms;
    int found = 0;
    for (uint32_t i = 0, n = 1; i < n && !found; i++) {
        uint32_t count = 0;
        if (scoreai_model_stats(c, i, &ms, &count) != SCOREAI_EOK) break;
        n = count;
        found = strcmp(ms.name, "perception") == 0;
    }
    DEMO_EXPECT(found && ms.monitored, "perception has a monitor%s", found && ms.mon_enforce ? " (enforced)" : "");
    if (found)
        printf("  checked %llu, outside the bounds %llu, novel %llu, refused %llu; latest: %s\n",
               (unsigned long long)ms.mon_checked, (unsigned long long)ms.mon_bounds,
               (unsigned long long)ms.mon_novel, (unsigned long long)ms.mon_refused, ms.mon_last);

    int upgraded = -1, inside11 = -1, right11 = -1, rolled = -1;
    if (pkgs) {
        printf("\n4. the gap closed: perception 1.1.0, trained down to standstill\n");
        const odd_scan_t *k = &odd_scans[2];               /* the creeping scan */
        char dir[512], n[64], v[32], rv[32] = "";
        int pe = 0, cls = -1;
        snprintf(dir, sizeof(dir), "%s/perception-1.1.0", pkgs);
        upgraded = scoreai_pkg_register(c, dir, n, sizeof(n), v, sizeof(v), &pe) == SCOREAI_EOK &&
                   scoreai_pkg_verify(c, "perception", "1.1.0", &pe) == SCOREAI_EOK &&
                   scoreai_pkg_activate(c, "perception", "1.1.0", &pe) == SCOREAI_EOK;
        DEMO_EXPECT(upgraded, "installed: signature, hashes and monitor verified; activated (%s)",
                    upgraded ? scoreai_pkg_detail(c) : scoreai_pkg_strerror(pe));
        scoreai_unload(c, s);
        scoreai_result_t r;
        memset(&r, 0, sizeof(r));
        if (upgraded && scoreai_load(c, "perception", "^1.0.0", &s, &info, &pe) == SCOREAI_EOK &&
            ask(c, s, k, &cls, &r) == SCOREAI_EOK) {
            inside11 = (r.monitor & SCOREAI_MON_CHECKED) && !(r.monitor & (SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL));
            right11 = cls == k->truth;
            printf("   %s with %s: truth %s, model %s, monitor %s\n", k->label, info.version,
                   demo_classes[k->truth], cls >= 0 ? demo_classes[cls] : "-", inside11 ? "inside" : r.monitor_detail);
        }
        DEMO_EXPECT(upgraded && !strcmp(info.version, "1.1.0") && inside11 == 1,
                    "the creeping scan is inside 1.1.0's trained domain (1.0.0 flagged it)");
        int rb = scoreai_pkg_rollback(c, "perception", rv, sizeof(rv), &pe);
        scoreai_unload(c, s);
        memset(&r, 0, sizeof(r));
        rolled = rb == SCOREAI_EOK && scoreai_load(c, "perception", "^1.0.0", &s, &info, &pe) == SCOREAI_EOK &&
                 ask(c, s, k, &cls, &r) == SCOREAI_EOK && !strcmp(info.version, "1.0.0") &&
                 (r.monitor & (SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL));
        DEMO_EXPECT(rolled, "rolled back to %s, which flags it again: %s", rv[0] ? rv : "?", r.monitor_detail);
    }

    printf("\nRESULT os=%s demo=odd scans=%d agree=%d flagged=%d wrong=%d wrong_flagged=%d refused=%d "
           "worst_model_us=%.0f upgrade=%d inside_1_1=%d right_1_1=%d rolled_back=%d\n", st.os, (int)N_SCANS,
           agree, flagged, wrong, wrong_flagged, found ? (int)ms.mon_refused : -1, worst_us,
           upgraded, inside11, right11, rolled);
    scoreai_unload(c, s);
    scoreai_close(c);
    return demo_done("demo_odd");
}
