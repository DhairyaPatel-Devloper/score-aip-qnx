/*
 * aip_platform_linux.c - Linux platform hooks
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Linux has no SCHED_SPORADIC and no message-driven priority inheritance, so
 * QM workers are plain threads. This is the honest difference the QNX build
 * exists to show; see docs/ARCHITECTURE.md.
 */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aip_core.h"
#include "aip_util.h"

typedef struct {
    void *(*fn)(void *);
    void    *arg;
    uint64_t cpus;
} qm_start_t;

/* Spatial isolation: the worker confines itself to its CPUs first. */
static void *qm_trampoline(void *p)
{
    qm_start_t st = *(qm_start_t *)p;
    free(p);
    if (st.cpus) {
        cpu_set_t set;
        CPU_ZERO(&set);
        for (int i = 0; i < 64 && i < CPU_SETSIZE; i++)
            if (st.cpus >> i & 1) CPU_SET(i, &set);
        int rc = pthread_setaffinity_np(pthread_self(), sizeof(set), &set);
        if (rc) aip_log("QM worker: CPU affinity 0x%llx refused (%s); running on any CPU",
                        (unsigned long long)st.cpus, strerror(rc));
    }
    return st.fn(st.arg);
}

int aip_platform_start_qm_worker(pthread_t *t, void *(*fn)(void *), void *arg,
                                 const aip_qm_sched_t *s, char *desc, size_t desc_len)
{
    qm_start_t *st = malloc(sizeof(*st));
    if (!st) return ENOMEM;
    st->fn = fn;
    st->arg = arg;
    st->cpus = s->cpus;
    size_t o = (size_t)snprintf(desc, desc_len, "SCHED_OTHER threads (Linux: no sporadic budget)");
    if (s->cpus && o < desc_len) {
        o += (size_t)snprintf(desc + o, desc_len - o, ", on CPU");
        for (int i = 0; i < 64 && o + 4 < desc_len; i++)
            if (s->cpus >> i & 1) o += (size_t)snprintf(desc + o, desc_len - o, " %d", i);
    }
    int rc = pthread_create(t, NULL, qm_trampoline, st);
    if (rc) free(st);
    return rc;
}

void aip_platform_trace(int event, uint32_t a, uint32_t b)
{
    (void)event; (void)a; (void)b;
}

void aip_platform_trace_str(int event, const char *s)
{
    (void)event; (void)s;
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
