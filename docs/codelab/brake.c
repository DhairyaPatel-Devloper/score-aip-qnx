/*
 * brake.c - the codelab's safety client: ask a signed perception model
 * whether to brake, with a hard 10 ms deadline.
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 *   Linux: cc -Iinclude docs/codelab/brake.c build/linux/libscoreai.a -lpthread -lm -o brake
 *   QNX:   qcc -Vgcc_ntox86_64 -Iinclude docs/codelab/brake.c build/qnx-x86_64/libscoreai.a -lm -o brake
 *
 *   ./brake <package-name> <obstacle_m> <speed_m_s>
 *
 * If the package carries an operating-domain monitor (codelab step 15), a
 * second line says whether the scan was inside what the model was trained on.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "scoreai.h"

#ifndef M_PI                              /* not ISO C; QNX and glibc have it */
#define M_PI 3.14159265358979323846
#endif

static const char *const classes[4] = { "CLEAR", "CAUTION", "BRAKE", "SENSOR_FAULT" };

/* 64 range beams over +-30 degrees, lane edges at 6 m, one 1.9 m wide obstacle
 * straight ahead; input 65 is the speed. Same geometry the model was trained on. */
static void scan(float *x, double obstacle_m, double speed)
{
    for (int i = 0; i < 64; i++) {
        double a = (-30.0 + 60.0 * i / 63.0) * M_PI / 180.0;
        double c = cos(a), s = sin(a);
        double r = s > 0 ? 6.0 / s : (s < 0 ? -6.0 / s : 1e9);
        if (obstacle_m > 0 && c > 1e-6) {
            double t = obstacle_m / c, y = t * s;
            if (fabs(y) <= 0.95 && t < r) r = t;
        }
        x[i] = (float)(r > 100.0 ? 0.0 : r);
    }
    x[64] = (float)speed;
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: brake <package> <obstacle_m> <speed_m_s>\n"); return 2; }
    scoreai_t c;
    int rc = scoreai_open(&c, NULL);           /* QNX: /dev/score/aip; Linux: $SCOREAI_SOCKET */
    if (rc) { fprintf(stderr, "open: %s\n", scoreai_strerror(rc)); return 1; }

    scoreai_session_t s;
    scoreai_model_info_t info;
    int pkg_err = 0;
    rc = scoreai_load(c, argv[1], "^1.0.0", &s, &info, &pkg_err);   /* the active verified version */
    if (rc) {
        fprintf(stderr, "load %s: %s (%s)\n", argv[1], scoreai_strerror(rc), scoreai_pkg_strerror(pkg_err));
        return 1;
    }

    float x[65], y[4];
    scan(x, atof(argv[2]), atof(argv[3]));
    scoreai_request_t rq = { .input = x, .input_size = sizeof(x),
                             .output = y, .output_capacity = sizeof(y),
                             .deadline_ns = scoreai_deadline_from_ms(10) };
    scoreai_result_t r;
    rc = scoreai_invoke(c, s, &rq, &r);
    if (rc == SCOREAI_EOK) {
        int best = 0;
        for (int i = 1; i < 4; i++) if (y[i] > y[best]) best = i;
        printf("%s %s (%s domain): %s in %.3f ms\n", argv[1], info.version,
               info.domain == SCOREAI_DOMAIN_SAFETY ? "safety" : "QM", classes[best],
               (double)r.total_ns / 1e6);
        if (r.monitor & SCOREAI_MON_CHECKED) {          /* the package carries a domain monitor */
            if (r.monitor & (SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL))
                printf("  outside what the model was trained on: %s\n", r.monitor_detail);
            else
                printf("  inside what the model was trained on\n");
        }
    } else {
        printf("%s: %s\n", argv[1], scoreai_strerror(rc));
    }
    scoreai_unload(c, s);
    scoreai_close(c);
    return rc == SCOREAI_EOK ? 0 : 1;
}
