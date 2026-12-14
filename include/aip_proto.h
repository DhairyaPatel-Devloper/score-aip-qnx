/*
 * aip_proto.h - wire protocol between libscoreai and the score-aip service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The same fixed-layout structs travel over both transports:
 *   QNX:   devctl() on /dev/score/aip (message passing, resource manager)
 *   Linux: SOCK_SEQPACKET UNIX socket, one frame per request/reply
 *
 * Variable-length request/reply data (invoke input and output) follows the
 * aip_msg_invoke_t header directly.
 */
#ifndef AIP_PROTO_H
#define AIP_PROTO_H

#include <stdint.h>
#include <stddef.h>

/* Protocol version. 3 (v0.3.0): HELLO handshake, status fields for the
 * version, the safety-lane gate, the ability lockdown and the black box.
 * 4 (v0.5.0): package detail. 5 (v0.6.0): operating-domain monitor fields
 * in the invoke reply and the model statistics, AIP_INV_IN_DOMAIN.
 * A client and a service that speak different versions refuse each other. */
#define AIP_PROTO_VERSION   5u

#define AIP_NAME_MAX        64
#define AIP_VER_MAX         32
#define AIP_PATH_MAX        256
#define AIP_INLINE_MAX      16384u            /* inline input or output bytes  */
#define AIP_SHM_MAX         (64u * 1024 * 1024) /* largest shared input buffer */

/* Command numbers. On QNX they are wrapped in devctl codes below. */
enum aip_cmd {
    AIP_C_STATUS      = 0x90,
    AIP_C_LOAD        = 0x91,
    AIP_C_UNLOAD      = 0x92,
    AIP_C_INVOKE      = 0x93,
    AIP_C_CANCEL      = 0x94,
    AIP_C_MODEL_STATS = 0x95,
    AIP_C_PKG         = 0x96,
    AIP_C_PKG_LIST    = 0x97,
    AIP_C_INVOKE_ASYNC = 0x98,    /* QNX: start a request; its end is a pulse */
    AIP_C_COLLECT     = 0x99,     /* QNX: fetch the result of a finished one */
    AIP_C_HELLO       = 0x9A      /* first request on a connection: versions */
};

/* Criticality domains (deployment configuration decides per model). */
enum aip_domain {
    AIP_DOMAIN_SAFETY = 1,   /* runs at the caller's priority, inline      */
    AIP_DOMAIN_QM     = 2    /* runs on budgeted QM workers (deferred reply) */
};

/* Load flags */
#define AIP_LOAD_DEV            0x1u   /* developer mode: raw backend path      */
#define AIP_LOAD_DEV_SAFETY     0x2u   /* developer mode: put it in the safety domain */

/* Invoke flags */
#define AIP_INV_PARTIAL_OK      0x1u   /* return what is ready when the deadline hits */
#define AIP_INV_INPUT_SHM       0x2u   /* input is in a shared buffer, not inline     */
#define AIP_INV_IN_DOMAIN       0x4u   /* refuse an input outside the trained domain  */

/* Lifecycle operations (S-CORE AI Model Package draft, ai_platform PR #19) */
enum aip_pkg_op {
    AIP_PKG_REGISTER = 1,
    AIP_PKG_VERIFY   = 2,
    AIP_PKG_ACTIVATE = 3,
    AIP_PKG_ROLLBACK = 4,
    AIP_PKG_APPROVE  = 5,   /* record last-known-good approval (health policy) */
    AIP_PKG_REMOVE   = 6,   /* delete a version that is neither active nor the rollback
                             * target (finding F6; services from 0.6.10) */
    AIP_PKG_SHADOW   = 7    /* run a verified version on copies of the active version's
                             * requests, never answering (services from 0.6.18):
                             * version "x.y.z" starts it, "-" stops it, "?" reports
                             * in detail, "?rN" gives row N of its class matrix */
};

/* Lifecycle states */
enum aip_pkg_state {
    AIP_PKGS_REGISTERED = 1,
    AIP_PKGS_VERIFIED   = 2,
    AIP_PKGS_ACTIVE     = 3,
    AIP_PKGS_INACTIVE   = 4    /* previously active, still verified */
};

/* ---- message structs ------------------------------------------------- */

/* The first request on every connection, and again after a reconnect: the
 * client and the service check that they speak the same protocol. A service
 * older than v0.3 does not know this command, which the client reports as
 * SCOREAI_EVERSION too. */
typedef struct {
    uint32_t client_proto;        /* in: AIP_PROTO_VERSION of the client */
    uint32_t server_proto;        /* out */
    int32_t  server_pid;          /* out: needed for shared-memory handles */
    int32_t  result;              /* out: SCOREAI_EOK or SCOREAI_EVERSION */
    char     client_version[16];  /* in: library version, e.g. "0.3.0" (logged) */
    char     server_version[16];  /* out: service version */
} aip_msg_hello_t;

typedef struct {
    uint32_t proto_version;       /* out */
    int32_t  server_pid;          /* out: needed for shared-memory handles */
    uint32_t models_loaded;       /* out */
    uint32_t sessions;            /* out */
    uint32_t connections;         /* out */
    uint32_t qm_queue_depth;      /* out */
    uint32_t qm_workers;          /* out */
    uint32_t dev_mode;            /* out */
    uint64_t uptime_ns;           /* out */
    uint64_t invokes;             /* out: totals since start */
    uint64_t ok;
    uint64_t timeouts;
    uint64_t partials;
    uint64_t cancels;
    uint64_t denials;
    uint64_t errors;
    char     os[16];              /* out: "qnx" or "linux" */
    char     backends[96];        /* out: compiled-in runtimes, comma list */
    char     qm_sched[96];        /* out: how QM workers are scheduled */
    char     access[64];          /* out: access control in force (secpol, group rules) */
    int32_t  result;              /* out: SCOREAI_E* */
    uint32_t restarts;            /* out: times the supervisor restarted the service */
    uint32_t supervised;          /* out: 1 when started by score-aip -W */
    uint32_t abilities_locked;    /* out: abilities the service gave up for good (QNX) */
    char     version[16];         /* out: service version, e.g. "0.3.0" */
    char     safety_gate[64];     /* out: who may open safety-domain sessions */
    char     last_crash[128];     /* out: what the previous instance was doing when
                                   *      it died (black box), "" if it did not */
} aip_msg_status_t;

typedef struct {
    char     name[AIP_NAME_MAX];      /* package name (or label in dev mode) */
    char     constraint[AIP_VER_MAX]; /* "*", "=1.0.0", ">=1.0.0", "^1.0.0"  */
    char     dev_backend[24];         /* dev mode: runtime id, e.g. "aip-stub" */
    char     dev_path[AIP_PATH_MAX];  /* dev mode: backend path, e.g. "stub:500" */
    uint32_t flags;                   /* AIP_LOAD_*                            */
    /* reply */
    uint32_t session_id;
    char     version[AIP_VER_MAX];    /* resolved package version */
    char     runtime[48];             /* runtime id and version used */
    uint32_t domain;                  /* AIP_DOMAIN_* */
    uint32_t input_bytes;             /* from the manifest interface (0 if dynamic) */
    uint32_t output_bytes;
    int32_t  pkg_error;               /* AIP_PKGE_* when result is SCOREAI_EVERIFY */
    int32_t  result;
} aip_msg_load_t;

typedef struct {
    uint32_t session_id;
    int32_t  result;
} aip_msg_unload_t;

typedef struct {
    uint32_t session_id;
    uint32_t flags;               /* AIP_INV_* */
    uint64_t deadline_ns;         /* absolute CLOCK_MONOTONIC, 0 = none */
    uint64_t shm_handle;          /* QNX: shm_handle_t when AIP_INV_INPUT_SHM */
    uint32_t input_len;           /* inline bytes after this header, or shm length */
    uint32_t output_cap;          /* largest output the caller accepts */
    /* reply */
    int32_t  result;
    uint32_t output_len;          /* bytes after this header in the reply */
    uint64_t latency_ns;          /* time spent in the backend */
    uint64_t queue_ns;            /* time spent waiting for a QM worker */
    uint32_t progress;            /* backend progress (tokens generated, layers run) */
    uint32_t domain;
    int32_t  served_prio;         /* priority the runtime ran at (-1: never ran) */
    uint64_t cpu_ns;              /* CPU time the runtime used (per-thread CPU clock) */
    uint32_t mon_flags;           /* operating-domain monitor: AIP_MON_* (core/aip_monitor.h) */
    float    mon_novelty;         /* novelty score / threshold, 0 without a novelty check */
    char     mon_detail[64];      /* the first value outside its trained bounds, or the novelty */
} aip_msg_invoke_t;

typedef struct {
    uint32_t session_id;
    uint32_t request_id;          /* Linux transport only */
    int32_t  result;
    uint32_t reserved;
} aip_msg_cancel_t;

typedef struct {
    uint32_t index;               /* in: entry to read */
    uint32_t count;               /* out: number of loaded models */
    char     name[AIP_NAME_MAX];
    char     version[AIP_VER_MAX];
    char     runtime[48];
    uint32_t domain;
    uint32_t sessions;
    uint32_t busy;
    uint32_t reserved0;
    uint64_t invokes, ok, timeouts, partials, cancels, errors;
    uint64_t p50_ns, p99_ns, max_ns, last_ns;   /* over the last 512 requests */
    uint64_t model_bytes;
    uint64_t cpu_ns;              /* total CPU time of this model's runtime */
    int32_t  result;
    uint32_t reserved1;
    int32_t  last_prio;           /* priority the last request ran at (-1: none yet) */
    int32_t  last_client_prio;    /* that request's client priority */
    uint32_t monitored;           /* 1 if the model carries an operating-domain monitor */
    uint32_t mon_enforce;         /* 1 if its deployment rule says monitor=enforce */
    uint64_t mon_checked, mon_bounds, mon_novel, mon_refused;
    char     mon_last[64];        /* the latest detail the monitor gave */
} aip_msg_model_stats_t;

typedef struct {
    uint32_t op;                  /* AIP_PKG_* */
    uint32_t reserved0;
    char     path[AIP_PATH_MAX];  /* register: package directory on the target */
    char     name[AIP_NAME_MAX];
    char     version[AIP_VER_MAX];
    /* reply */
    char     out_name[AIP_NAME_MAX];
    char     out_version[AIP_VER_MAX];
    char     detail[112];         /* what the service measured or found, e.g. admission */
    int32_t  pkg_error;           /* AIP_PKGE_* */
    int32_t  result;
} aip_msg_pkg_t;

typedef struct {
    uint32_t index;
    uint32_t count;
    char     name[AIP_NAME_MAX];
    char     version[AIP_VER_MAX];
    uint32_t state;               /* AIP_PKGS_* */
    uint32_t lkg;                 /* approved last-known-good */
    char     runtime[48];
    char     key_id[20];          /* trust key that verified it */
    int32_t  result;
    uint32_t reserved;
} aip_msg_pkg_list_t;

/* ---- asynchronous requests (QNX only) --------------------------------- */
#define AIP_EVENT_BYTES 64

/* Request: this struct, then inv.input_len inline input bytes (no shared
 * memory). event holds the client's struct sigevent after MsgRegisterEvent()
 * on its connection to the service: a handle that only this service may
 * deliver. Reply: the same struct with ticket and result. When the request
 * ends, the service delivers the event, with the ticket as its value if the
 * client made it updateable (SIGEV_MAKE_UPDATEABLE). */
typedef struct {
    aip_msg_invoke_t inv;
    uint8_t  event[AIP_EVENT_BYTES];
    uint32_t ticket;              /* out */
    int32_t  result;              /* out: SCOREAI_EOK = started */
} aip_msg_invoke_async_t;

/* Request: ticket, and the output capacity in r.output_cap. Reply: r as an
 * invoke reply (r.result SCOREAI_EBUSY while it has not finished), then
 * r.output_len bytes of output. */
typedef struct {
    uint32_t ticket;
    uint32_t reserved;
    aip_msg_invoke_t r;
} aip_msg_collect_t;

/* ---- QNX devctl codes ------------------------------------------------ */
#ifdef __QNX__
#include <devctl.h>
#define AIP_DCMD(c, type)   __DIOTF(_DCMD_MISC, (c), type)
#define AIP_CMD_STATUS      __DIOF(_DCMD_MISC, AIP_C_STATUS, aip_msg_status_t)
#define AIP_CMD_LOAD        AIP_DCMD(AIP_C_LOAD, aip_msg_load_t)
#define AIP_CMD_UNLOAD      AIP_DCMD(AIP_C_UNLOAD, aip_msg_unload_t)
#define AIP_CMD_INVOKE      AIP_DCMD(AIP_C_INVOKE, aip_msg_invoke_t)
#define AIP_CMD_CANCEL      AIP_DCMD(AIP_C_CANCEL, aip_msg_cancel_t)
#define AIP_CMD_MODEL_STATS AIP_DCMD(AIP_C_MODEL_STATS, aip_msg_model_stats_t)
#define AIP_CMD_PKG         AIP_DCMD(AIP_C_PKG, aip_msg_pkg_t)
#define AIP_CMD_PKG_LIST    AIP_DCMD(AIP_C_PKG_LIST, aip_msg_pkg_list_t)
#define AIP_CMD_INVOKE_ASYNC AIP_DCMD(AIP_C_INVOKE_ASYNC, aip_msg_invoke_async_t)
#define AIP_CMD_COLLECT     AIP_DCMD(AIP_C_COLLECT, aip_msg_collect_t)
#define AIP_CMD_HELLO       AIP_DCMD(AIP_C_HELLO, aip_msg_hello_t)
#endif

/* ---- Linux socket framing -------------------------------------------- */
typedef struct {
    uint32_t cmd;                 /* enum aip_cmd */
    uint32_t request_id;          /* echoed in the reply */
    uint32_t len;                 /* payload bytes after this header */
    int32_t  status;              /* reply: transport status (0 = ok, else errno) */
} aip_frame_t;

#define AIP_FRAME_MAX  (sizeof(aip_frame_t) + sizeof(aip_msg_invoke_t) + AIP_INLINE_MAX)

#endif /* AIP_PROTO_H */
