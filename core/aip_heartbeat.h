/*
 * aip_heartbeat.h - alive supervision between `score-aip -W` and its service
 * SPDX-License-Identifier: Apache-2.0
 *
 * The supervisor notices a service that dies (waitpid). A service that hangs
 * (stopped, deadlocked, stuck) is worse: it holds its clients. On QNX a
 * client whose deadline fires while it is reply-blocked waits for the server
 * to answer the unblock pulse, so a frozen server keeps it blocked; only the
 * server's death releases it. So the service beats: every AIP_HB_PERIOD_MS a
 * thread checks that the core's lock is not stuck and stores the time in a
 * small shared-memory object the supervisor created. When the beat is older
 * than the hang limit (SCOREAI_HANG_MS, default 500 ms; 0 turns it off), the
 * supervisor kills the service and starts it again, like after a crash.
 */
#ifndef AIP_HEARTBEAT_H
#define AIP_HEARTBEAT_H

#include <stdatomic.h>
#include <stdint.h>

#define AIP_HB_MAGIC        0x53434842u      /* "SCHB" */
#define AIP_HB_PERIOD_MS    50u
#define AIP_HB_STUCK_MS     200u             /* core lock busy this long: stop beating */
#define AIP_HB_HANG_MS      500u             /* supervisor default */
#define AIP_HB_START_MS     10000u           /* supervisor default: the first beat within this long */
#define AIP_HB_ENV          "SCOREAI_HEARTBEAT"
#define AIP_HB_HANG_ENV     "SCOREAI_HANG_MS"
#define AIP_HB_START_ENV    "SCOREAI_START_MS"

typedef struct {
    uint32_t magic;
    uint32_t period_ms;
    _Atomic uint64_t beat_ns;      /* aip_now_ns() of the last healthy beat, 0 = none yet */
    _Atomic uint32_t stalls;       /* beats skipped because the core lock was stuck */
    _Atomic int32_t pid;           /* the service that beats */
} aip_hb_t;

struct aip_core;
/* Service side: start beating if a supervisor gave us SCOREAI_HEARTBEAT.
 * Returns 1 if beating, 0 if not supervised, -1 on error (logged). */
int  aip_hb_start(struct aip_core *core);
/* For status output: "every 50 ms (hang limit 500 ms)" or "off". */
void aip_hb_desc(char *out, unsigned len);

/* Supervisor side */
aip_hb_t *aip_hb_create(char *name, unsigned len);   /* fills name, sets the env var */
void      aip_hb_destroy(aip_hb_t *hb, const char *name);
unsigned  aip_hb_hang_ms(void);                      /* from SCOREAI_HANG_MS */
unsigned  aip_hb_start_ms(void);                     /* from SCOREAI_START_MS */

/* core/aip_core.c: 1 if the core's lock could be taken right now */
int  aip_core_lock_probe(struct aip_core *core);

#endif
