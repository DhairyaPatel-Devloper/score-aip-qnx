/*
 * aip_blackbox.h - the service's crash flight recorder
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Like an event data recorder in a car: the service writes every request it
 * starts and ends into a small ring in a named shared-memory object
 * (QNX: /dev/shmem, Linux: /dev/shm). The object outlives the process. When
 * the service dies, whatever was in flight is still there; the instance the
 * supervisor starts next reads it, writes a post-mortem and reports a summary
 * in `scoreai status`. `scoreai blackbox` reads the ring at any time.
 *
 * Writers claim a slot with one atomic add and publish it by writing its
 * sequence number last, so request threads never take a lock for it. If the
 * ring laps a writer that was preempted mid-entry, the newer writer finds
 * the slot busy and drops its event instead of sharing the slot.
 */
#ifndef AIP_BLACKBOX_H
#define AIP_BLACKBOX_H

#include <stdint.h>
#include <stddef.h>
#include <stdatomic.h>
#include <string.h>
#include <stdio.h>

#include "scoreai.h"

#define AIP_BB_MAGIC   0x53434242u   /* "SCBB" */
#define AIP_BB_LAYOUT  1u
#define AIP_BB_SLOTS   64u

enum aip_bb_event {
    AIP_BB_START  = 1,   /* a request started running (prio = priority it runs at) */
    AIP_BB_END    = 2,   /* it ended (status, dur_us = time in the runtime) */
    AIP_BB_LOAD   = 3,   /* a session was opened (status) */
    AIP_BB_UNLOAD = 4,
    AIP_BB_DENY   = 5,   /* a request was refused by the access policy or the safety gate */
    AIP_BB_DOMAIN = 6    /* the session's input crossed its model's trained domain: status =
                            the SCOREAI_MON_* flags when it went outside, 0 when it came back;
                            dur_us = novelty in thousandths of the threshold (0.6.4) */
};

typedef struct {
    _Atomic uint64_t seq;        /* 0 = never written, else event number + 1 (written last) */
    uint64_t t_ns;               /* CLOCK_MONOTONIC (one clock for every process) */
    uint32_t event;              /* enum aip_bb_event */
    int32_t  client_pid;
    uint32_t session;
    uint32_t domain;             /* AIP_DOMAIN_* */
    int32_t  status;             /* SCOREAI_E* */
    int32_t  prio;               /* START: priority it runs at */
    uint32_t dur_us;             /* END: time inside the runtime */
    _Atomic uint32_t busy;       /* 1 while a writer owns the slot */
    char     model[32];
} aip_bb_entry_t;

typedef struct {
    uint32_t magic;
    uint32_t layout;
    int32_t  pid;                /* the instance writing it */
    uint32_t clean_exit;         /* 1 after an orderly shutdown */
    uint64_t t_start_ns;         /* when that instance started */
    _Atomic uint64_t head;       /* events written so far */
    char     version[16];        /* its version */
    aip_bb_entry_t e[AIP_BB_SLOTS];
} aip_bb_t;

/* The shared-memory name for a service endpoint: "/scoreai-bb" followed by
 * the endpoint with every '/' and '.' replaced by '_'. */
static inline void aip_bb_name(const char *endpoint, char *out, size_t len)
{
    static const char pre[] = "/scoreai-bb";
    size_t n = 0;
    for (const char *p = pre; *p && n + 1 < len; p++) out[n++] = *p;
    for (const char *p = endpoint ? endpoint : ""; *p && n + 1 < len; p++)
        out[n++] = (*p == '/' || *p == '.') ? '_' : *p;
    if (len) out[n < len ? n : len - 1] = '\0';
}

/* Copy the ring's events in the order they happened. Returns how many. */
/* What a DOMAIN event says, for scoreai blackbox and the post-mortem. The
 * novelty is shown only when it is the reason (SCOREAI_MON_NOVEL): an input
 * outside its bounds alone can look ordinary to the autoencoder. */
static inline void aip_bb_domain_desc(const aip_bb_entry_t *e, char *out, size_t cap)
{
    if (!e->status) {
        snprintf(out, cap, "back inside the trained domain");
        return;
    }
    int bounds = (e->status & SCOREAI_MON_BOUNDS) != 0, novel = (e->status & SCOREAI_MON_NOVEL) != 0;
    if (novel)
        snprintf(out, cap, "outside the trained domain (%snovel, %.2fx the threshold)",
                 bounds ? "bounds; " : "", (double)e->dur_us / 1000.0);
    else
        snprintf(out, cap, "outside the trained domain (bounds)");
}

static inline size_t aip_bb_snapshot(const aip_bb_t *bb, aip_bb_entry_t *out, size_t cap)
{
    uint64_t head = atomic_load_explicit(&((aip_bb_t *)bb)->head, memory_order_acquire);
    uint64_t first = head > AIP_BB_SLOTS ? head - AIP_BB_SLOTS : 0;
    size_t n = 0;
    for (uint64_t i = first; i < head && n < cap; i++) {
        const aip_bb_entry_t *e = &bb->e[i % AIP_BB_SLOTS];
        uint64_t s1 = atomic_load_explicit(&((aip_bb_entry_t *)e)->seq, memory_order_acquire);
        if (s1 != i + 1) continue;               /* overwritten or not finished */
        memcpy(&out[n], e, sizeof(*e));
        atomic_thread_fence(memory_order_acquire);
        if (atomic_load_explicit(&((aip_bb_entry_t *)e)->seq, memory_order_relaxed) != s1) continue;
        n++;
    }
    return n;
}

#endif
