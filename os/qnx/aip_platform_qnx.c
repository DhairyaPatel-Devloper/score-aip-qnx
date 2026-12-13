/*
 * aip_platform_qnx.c - QNX OS 8.0 platform hooks
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * QM workers run under SCHED_SPORADIC: at hi_prio while their execution
 * budget lasts, then at lo_prio until the budget is replenished. A planner
 * that wants the whole CPU therefore gets budget/period of it at hi_prio and
 * only leftovers after that, whatever it is asked to do. Safety-domain work
 * never touches these threads: it runs inline in the resource manager thread
 * at the requesting client's priority (message-driven priority inheritance).
 *
 * If SCHED_SPORADIC is refused (EPERM: priority above what this process may
 * use without PROCMGR_AID_PRIORITY, or bad parameters) the worker falls back
 * to SCHED_RR at lo_prio, then to an inherited policy, and says so in
 * `scoreai status`.
 *
 * Trace events go to the kernel trace buffer as user events
 * (_NTO_TRACE_USERFIRST + AIP_TR_*), visible in tracelogger / traceprinter /
 * Momentics System Profiler next to the kernel's own scheduling events.
 */
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/neutrino.h>
#include <sys/trace.h>

#include "aip_core.h"

static void us_to_ts(int us, struct timespec *ts)
{
    ts->tv_sec = us / 1000000;
    ts->tv_nsec = (long)(us % 1000000) * 1000L;
}

static int start_with(pthread_t *t, void *(*fn)(void *), void *arg, int policy,
                      const struct sched_param *sp)
{
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);
    int rc = pthread_attr_setschedpolicy(&a, policy);
    if (rc == 0) rc = pthread_attr_setschedparam(&a, sp);
    if (rc == 0) rc = pthread_create(t, &a, fn, arg);
    pthread_attr_destroy(&a);
    return rc;
}

int aip_platform_start_qm_worker(pthread_t *t, void *(*fn)(void *), void *arg,
                                 const aip_qm_sched_t *s, char *desc, size_t desc_len)
{
    struct sched_param sp;
    int rc = EINVAL;

    if (s->hi_prio > s->lo_prio && s->budget_us > 0 && s->budget_us < s->period_us) {
        memset(&sp, 0, sizeof(sp));
        sp.sched_priority = s->hi_prio;
        sp.sched_ss_low_priority = s->lo_prio;
#ifdef SS_REPL_MAX
        sp.sched_ss_max_repl = SS_REPL_MAX < 8 ? SS_REPL_MAX : 8;
#else
        sp.sched_ss_max_repl = 4;
#endif
        us_to_ts(s->period_us, &sp.sched_ss_repl_period);
        us_to_ts(s->budget_us, &sp.sched_ss_init_budget);
        rc = start_with(t, fn, arg, SCHED_SPORADIC, &sp);
        if (rc == 0) {
            snprintf(desc, desc_len, "SCHED_SPORADIC prio %d (budget %d ms / %d ms), then %d",
                     s->hi_prio, s->budget_us / 1000, s->period_us / 1000, s->lo_prio);
            return 0;
        }
    }
    memset(&sp, 0, sizeof(sp));
    sp.sched_priority = s->lo_prio;
    int rc2 = start_with(t, fn, arg, SCHED_RR, &sp);
    if (rc2 == 0) {
        snprintf(desc, desc_len, "SCHED_RR prio %d (sporadic refused: %s)", s->lo_prio,
                 strerror(rc));
        return 0;
    }
    snprintf(desc, desc_len, "inherited scheduling (sporadic: %s, RR: %s)", strerror(rc),
             strerror(rc2));
    return pthread_create(t, NULL, fn, arg);
}

void aip_platform_trace(int event, uint32_t a, uint32_t b)
{
    /* Cheap when tracing is off; never blocks. */
    (void)trace_logi(_NTO_TRACE_USERFIRST + event, a, b);
}

const char *aip_platform_os(void) { return "qnx"; }

/* sched_curpriority is the priority the kernel schedules this thread at now.
 * In a resource-manager thread serving a request it is the sending client's
 * priority: message-driven priority inheritance, made visible. */
int aip_platform_cur_prio(void)
{
    struct sched_param sp;
    int pol;
    if (pthread_getschedparam(pthread_self(), &pol, &sp) != EOK) return -1;
    return sp.sched_curpriority;
}
