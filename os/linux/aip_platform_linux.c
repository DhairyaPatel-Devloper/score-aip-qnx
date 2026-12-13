/*
 * aip_platform_linux.c - Linux platform hooks
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Linux has no SCHED_SPORADIC and no message-driven priority inheritance, so
 * QM workers are plain threads. This is the honest difference the QNX build
 * exists to show; see docs/ARCHITECTURE.md.
 */
#include <pthread.h>
#include <stdio.h>

#include "aip_core.h"

int aip_platform_start_qm_worker(pthread_t *t, void *(*fn)(void *), void *arg,
                                 const aip_qm_sched_t *s, char *desc, size_t desc_len)
{
    (void)s;
    snprintf(desc, desc_len, "SCHED_OTHER threads (Linux: no sporadic budget)");
    return pthread_create(t, NULL, fn, arg);
}

void aip_platform_trace(int event, uint32_t a, uint32_t b)
{
    (void)event; (void)a; (void)b;
}

const char *aip_platform_os(void) { return "linux"; }

/* A Linux server thread keeps its own priority whatever the client's. */
int aip_platform_cur_prio(void)
{
    struct sched_param sp;
    int pol;
    if (pthread_getschedparam(pthread_self(), &pol, &sp) != 0) return -1;
    return sp.sched_priority;
}
