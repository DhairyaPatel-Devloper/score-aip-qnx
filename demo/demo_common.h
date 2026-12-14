/*
 * demo_common.h - helpers shared by the demos
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef DEMO_COMMON_H
#define DEMO_COMMON_H

#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "scoreai.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int demo_failures;

#define DEMO_EXPECT(cond, ...) do {                                   \
        int _ok = (cond);                                             \
        printf("  [%s] ", _ok ? "PASS" : "FAIL");                     \
        printf(__VA_ARGS__);                                          \
        printf("\n");                                                 \
        if (!_ok) demo_failures++;                                    \
    } while (0)

static inline double demo_ms(uint64_t ns) { return (double)ns / 1e6; }

/* usleep() left POSIX in 2008; nanosleep() is in both libcs. */
static inline void demo_sleep_ms(unsigned ms)
{
    struct timespec ts = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

static inline scoreai_t demo_open(void)
{
    scoreai_t c;
    const char *path = getenv("SCOREAI_PATH");
    int rc = scoreai_open(&c, path);
    if (rc) {
        fprintf(stderr, "cannot reach score-aip (%s): %s\n", path ? path : "default path",
                scoreai_strerror(rc));
        exit(2);
    }
    return c;
}

/* A demo that loads `name` needs it installed and active. Run by hand
 * against a service started without packages or a trusted key, it says what
 * to set up instead of failing every check: 2 = not installed. 0 when it
 * loads, or when this caller may not load it (the demo's checks decide). */
static inline int demo_require_model(const char *demo, const char *name, const char *pkg)
{
    scoreai_t c;
    if (scoreai_open(&c, getenv("SCOREAI_PATH")) != SCOREAI_EOK) return 0;   /* demo_open() reports it */
    scoreai_session_t s = 0;
    int pe = 0, rc = scoreai_load(c, name, "^1.0.0", &s, NULL, &pe);
    if (rc == SCOREAI_EOK) scoreai_unload(c, s);
    scoreai_close(c);
    if (rc != SCOREAI_EVERIFY) return 0;
    printf("%s: %s is not installed in this service (%s). Install it on a service that\n"
           "trusts its key, for example:\n"
           "  score-aip -K models/trust -c models/deploy.conf &\n"
           "  scoreai pkg install models/packages/%s\n"
           "or let scripts/run_demo.sh %s set it all up.\n", demo, name, scoreai_pkg_strerror(pe), pkg, demo);
    return 2;
}

/* Load a signed package; if it is not installed and the service runs in
 * developer mode, fall back to an unsigned model file. */
static inline int demo_load(scoreai_t c, const char *name, const char *dev_runtime,
                            const char *dev_path, int dev_domain, scoreai_session_t *s,
                            scoreai_model_info_t *info)
{
    int pe = 0;
    int rc = scoreai_load(c, name, "^1.0.0", s, info, &pe);
    if (rc == SCOREAI_EOK) return rc;
    if (rc == SCOREAI_EVERIFY)
        fprintf(stderr, "  package %s not loadable (%s)", name, scoreai_pkg_strerror(pe));
    else
        fprintf(stderr, "  package %s: %s", name, scoreai_strerror(rc));
    if (!dev_runtime) { fprintf(stderr, "\n"); return rc; }
    fprintf(stderr, "; trying developer mode %s\n", dev_path);
    rc = scoreai_load_dev(c, dev_runtime, dev_path, name, dev_domain, s);
    if (rc == SCOREAI_EOK && info) {
        memset(info, 0, sizeof(*info));
        snprintf(info->version, sizeof(info->version), "dev");
        snprintf(info->runtime, sizeof(info->runtime), "%s", dev_runtime);
        info->domain = (uint32_t)dev_domain;
    }
    return rc;
}

/* Forward scan with one stationary obstacle in the ego lane (0 = none);
 * same geometry as tools/train/perception_data.py. */
static inline void demo_scan(float *x, double obstacle_m, double speed)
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

static inline int demo_argmax4(const float *y)
{
    int b = 0;
    for (int i = 1; i < 4; i++) if (y[i] > y[b]) b = i;
    return b;
}

static const char *const demo_classes[4] = { "CLEAR", "CAUTION", "BRAKE", "SENSOR_FAULT" };

/* Run the calling thread at a fixed real-time priority. On QNX this is the
 * priority the service thread inherits when it receives our message. */
static inline int demo_set_prio(int prio)
{
    struct sched_param sp;
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = prio;
    return pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);
}

static int demo_cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static inline uint64_t demo_pct(uint64_t *v, size_t n, double p)
{
    if (!n) return 0;
    qsort(v, n, sizeof(uint64_t), demo_cmp_u64);
    size_t i = (size_t)((double)(n - 1) * p + 0.5);
    return v[i];
}

static inline void demo_sleep_until(uint64_t t_ns)
{
    struct timespec ts = { (time_t)(t_ns / 1000000000ull), (long)(t_ns % 1000000000ull) };
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {}
}

static inline int demo_done(const char *name)
{
    printf("\n%s: %s (%d failed check%s)\n", name, demo_failures ? "FAIL" : "PASS", demo_failures,
           demo_failures == 1 ? "" : "s");
    return demo_failures ? 1 : 0;
}

#endif
