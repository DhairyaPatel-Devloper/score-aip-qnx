/*
 * aip_core.h - OS-independent service core of score-aip
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The transports (os/qnx: resource manager; os/linux: UNIX socket) turn
 * client messages into calls on this core. The core owns:
 *  - connections (one per client open()/socket), with refcounts so a job
 *    in flight keeps its connection alive after the client disconnects;
 *  - sessions (per-client handles on a shared, verified model);
 *  - jobs: a request in flight. Safety-domain jobs run synchronously in the
 *    calling transport thread (on QNX that thread runs at the client's
 *    priority). QM-domain jobs go to budgeted worker threads and complete
 *    through a callback (on QNX a deferred MsgReplyv());
 *  - cancellation by job key (QNX: the client's rcvid from the unblock pulse).
 */
#ifndef AIP_CORE_H
#define AIP_CORE_H

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <sys/types.h>

#include "aip_proto.h"
#include "aip_backend.h"

typedef struct aip_core aip_core_t;
typedef struct aip_conn aip_conn_t;
typedef struct aip_session aip_session_t;
typedef struct aip_job aip_job_t;

typedef struct {
    pid_t pid;
    uid_t uid;
    gid_t gid;
} aip_client_id_t;

/* How QM workers are scheduled. QNX: SCHED_SPORADIC (budget per period at
 * hi_prio, then lo_prio). Linux: plain threads (no budget support). */
typedef struct {
    int workers;          /* number of QM worker threads (0 = run QM inline) */
    int hi_prio;          /* priority while budget remains */
    int lo_prio;          /* priority after the budget is spent */
    int budget_us;        /* initial budget per replenishment period */
    int period_us;        /* replenishment period */
    uint64_t cpus;        /* CPUs the workers may run on (bit n = CPU n), 0 = any:
                           * keeps the LLM off the CPUs the safety path uses */
} aip_qm_sched_t;

typedef struct {
    const char    *store_dir;        /* package store */
    const char    *trust_dir;        /* trusted signing keys */
    const char    *deploy_conf;      /* deployment config (domains, params), may be NULL */
    int            dev_mode;         /* allow unsigned raw-path loads (admin only) */
    int            max_sessions_per_conn;
    aip_qm_sched_t qm;
    const char    *endpoint;         /* service path or socket: names the black box, may be NULL */
} aip_core_config_t;

struct aip_job {
    /* --- set by the transport --- */
    aip_conn_t   *conn;
    uint64_t      key;               /* unique cancellation key (QNX: rcvid) */
    uint32_t      session_id;
    uint32_t      flags;             /* AIP_INV_* */
    uint64_t      deadline_ns;
    int           client_prio;
    const uint8_t *in;               /* input bytes (inline copy or shm mapping) */
    uint32_t      in_len;
    uint8_t      *out;               /* output buffer, out_cap bytes */
    uint32_t      out_cap;
    /* QM jobs only: called once, from a worker or a canceller, when done */
    void        (*complete)(aip_job_t *job);
    void         *tctx;              /* transport data for the reply */
    /* --- set by the core --- */
    int32_t       result;            /* SCOREAI_E* */
    uint32_t      out_len;
    uint64_t      latency_ns;
    uint64_t      queue_ns;
    uint64_t      cpu_ns;            /* CPU time of the runtime (thread CPU clock) */
    int           served_prio;       /* priority the runtime ran at, -1 if it never ran */
    uint32_t      progress;
    uint32_t      domain;
    uint32_t      mon_flags;         /* operating-domain monitor: AIP_MON_* */
    float         mon_novelty;
    char          mon_detail[64];
    /* --- internal --- */
    atomic_int    cancel;            /* AIP_STOP_* */
    int           state;
    uint64_t      enq_ns;
    aip_session_t *sess;
    aip_job_t    *qnext;             /* QM queue */
    aip_job_t    *anext, *aprev;     /* active list */
};

enum { AIP_SUBMIT_DONE = 0, AIP_SUBMIT_QUEUED = 1 };

aip_core_t *aip_core_create(const aip_core_config_t *cfg);
void        aip_core_destroy(aip_core_t *core);
const char *aip_core_qm_desc(aip_core_t *core);

aip_conn_t *aip_conn_open(aip_core_t *core, const aip_client_id_t *id);
/* Client went away: frees its idle sessions, cancels its jobs. Running jobs
 * finish (and drop their reference) on their own thread. */
void        aip_conn_close(aip_core_t *core, aip_conn_t *conn);
const aip_client_id_t *aip_conn_id(const aip_conn_t *conn);

int  aip_core_load(aip_core_t *core, aip_conn_t *conn, aip_msg_load_t *m);
/* The domain a load request would get (deployment config, or the developer
 * flag), so the OS layer can check the safety gate before loading. */
int  aip_core_domain_of(aip_core_t *core, const aip_msg_load_t *m);
int  aip_core_unload(aip_core_t *core, aip_conn_t *conn, uint32_t session_id);

/* Run or queue a job. AIP_SUBMIT_DONE: job->result etc. are set and the
 * caller replies. AIP_SUBMIT_QUEUED: the core calls job->complete later. */
int  aip_core_submit(aip_core_t *core, aip_job_t *job);
/* Cancel the job with this key. Returns 1 if found. A queued job completes
 * right away (from this thread); a running one stops at its next check. */
int  aip_core_cancel(aip_core_t *core, uint64_t key, int reason);
/* Cancel whatever runs on a session owned by conn (explicit cancel). */
int  aip_core_cancel_session(aip_core_t *core, aip_conn_t *conn, uint32_t session_id);

void aip_core_status(aip_core_t *core, aip_msg_status_t *st);
/* Handshake: fill the service's side of a HELLO, refuse another protocol. */
void aip_core_hello(aip_core_t *core, aip_msg_hello_t *h, const aip_client_id_t *id);
int  aip_core_model_stats(aip_core_t *core, aip_msg_model_stats_t *st);
int  aip_core_pkg(aip_core_t *core, aip_msg_pkg_t *m);
int  aip_core_pkg_list(aip_core_t *core, aip_msg_pkg_list_t *m);
void aip_core_count_denial(aip_core_t *core);
/* What the OS layer enforces, for `scoreai status`. */
void aip_core_set_security(aip_core_t *core, const char *safety_gate, uint32_t abilities_locked);
/* The latest timing admission ("perception 1.0.0 admitted: p99 ..."), "" if none */
void aip_core_last_admission(aip_core_t *core, char *out, size_t len);

/* One line per shadow (a version running on copies of the active version's
 * requests): versions, frames compared, agreement, drops, p99, state. For
 * the status file. Returns the length written. */
size_t aip_core_shadow_text(aip_core_t *core, char *out, size_t len);


/* Platform hooks, implemented per OS in os/<os>/aip_platform_*.c */
int  aip_platform_start_qm_worker(pthread_t *t, void *(*fn)(void *), void *arg,
                                  const aip_qm_sched_t *s, char *desc, size_t desc_len);
void aip_platform_trace(int event, uint32_t a, uint32_t b);
/* A user string event (QNX: trace_logf). Not for hot paths. */
void aip_platform_trace_str(int event, const char *s);
const char *aip_platform_os(void);

/* score-aip -W: run the service as a child and restart it when it dies
 * (core/aip_supervise.c). Returns the supervisor's exit status. */
int  aip_supervise(int argc, char **argv);
/* Priority the calling thread runs at right now (QNX: sched_curpriority, which
 * includes message-driven priority inheritance), -1 if unknown. */
int  aip_platform_cur_prio(void);

/* tracelogger user event codes (offset from _NTO_TRACE_USERFIRST on QNX).
 * tools/kernel_trace.py reads them back from traceprinter output; the thread
 * that emitted an event is the one the kernel shows running on that CPU. */
enum {
    AIP_TR_ID      = 0,  /* string: "score-aip <version> trace=1 base=<USERFIRST> pid=..." */
    AIP_TR_SUBMIT  = 1,  /* a = session, b = domain */
    AIP_TR_START   = 2,  /* a = session, b = queue time us */
    AIP_TR_DONE    = 3,  /* a = session, b = latency us */
    AIP_TR_CANCEL  = 4,  /* a = session, b = reason */
    AIP_TR_PARTIAL = 5,  /* a = session, b = progress */
    AIP_TR_RECV    = 6,  /* a = client pid, b = client tid: a request arrived */
    AIP_TR_UNBLOCK = 7   /* a = rcvid, b = 1 if it stopped a running job */
};

/* Black box (core/aip_blackbox.c): open the endpoint's recorder, report what
 * a crashed previous instance was doing into last_crash ("" if nothing). */
int  aip_bb_open(const char *endpoint, char *last_crash, size_t len);
void aip_bb_record(uint32_t event, int32_t client_pid, uint32_t session, uint32_t domain,
                   const char *model, int32_t status, int32_t prio, uint64_t dur_ns);
void aip_bb_close(void);

#endif
