/*
 * scoreai.h - client API of the score-aip inference service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * score-aip implements parts of the Eclipse S-CORE AI Platform feature
 * request (https://eclipse-score.github.io/score/main/features/ai_platform/)
 * and the AI Model Package draft (eclipse-score/ai_platform#2, PR #19) as a
 * QNX OS 8.0 resource manager. The same API works against the Linux build of
 * the service, which is used for CI.
 *
 * Thread safety: on QNX a connection may be shared by threads (each call is
 * one message). On Linux, use one connection per thread.
 */
#ifndef SCOREAI_H
#define SCOREAI_H

#include <stdint.h>
#include <stddef.h>

#include "scoreai_version.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- status codes ---------------------------------------------------- */
#define SCOREAI_EOK          0    /* success                                   */
#define SCOREAI_ETIMEOUT    -1    /* deadline reached, no result               */
#define SCOREAI_EDENIED     -2    /* refused by the access policy              */
#define SCOREAI_ENOMODEL    -3    /* no such session / model                   */
#define SCOREAI_EBUSY       -4    /* session already has a request in flight, or quota */
#define SCOREAI_EBACKEND    -5    /* runtime failed                            */
#define SCOREAI_EINVAL      -6    /* bad argument                              */
#define SCOREAI_ECANCEL     -7    /* cancelled (explicit cancel or disconnect) */
#define SCOREAI_EINTERNAL   -8    /* service or transport failure              */
#define SCOREAI_EPARTIAL    -9    /* deadline reached, partial result returned */
#define SCOREAI_EVERIFY     -10   /* package lifecycle refused; see pkg error  */
#define SCOREAI_ENOSYS      -11   /* not supported by this build               */
#define SCOREAI_EUNAVAIL    -12   /* service gone (crashed or restarting); the
                                     next call reopens it and restores sessions */
#define SCOREAI_EDOMAIN     -14   /* input outside the model's trained domain, refused
                                     (SCOREAI_F_IN_DOMAIN or the deployment rule) */
#define SCOREAI_EVERSION    -13   /* client and service speak different protocol
                                     versions (see scoreai_server_version()) */

/* ---- lifecycle error codes (names from ai_platform PR #19) ------------ */
enum {
    SCOREAI_PKG_OK = 0,
    SCOREAI_PKG_INVALID_PACKAGE,
    SCOREAI_PKG_IDENTITY_CONFLICT,
    SCOREAI_PKG_STORAGE_ERROR,
    SCOREAI_PKG_NOT_FOUND,
    SCOREAI_PKG_SIGNATURE_INVALID,
    SCOREAI_PKG_HASH_MISMATCH,
    SCOREAI_PKG_RUNTIME_INCOMPATIBLE,
    SCOREAI_PKG_NOT_VERIFIED,
    SCOREAI_PKG_NO_ROLLBACK_TARGET,
    SCOREAI_PKG_ROLLBACK_FORBIDDEN,
    SCOREAI_PKG_NO_ACTIVE_VERSION,
    SCOREAI_PKG_VERSION_UNSATISFIED,
    SCOREAI_PKG_INVALID_ARGUMENT,
    /* score-aip extension: activation measured the model on this computer
     * and its p99 run time is over the budget_us in the deployment config */
    SCOREAI_PKG_BUDGET_EXCEEDED,
    /* score-aip extension: remove refused the active version, or the one a
     * rollback would select now */
    SCOREAI_PKG_VERSION_IN_USE,
    /* score-aip extension: activation refused until the version has run in
     * shadow on the frames its deployment rule asks for (shadow_frames=N) */
    SCOREAI_PKG_SHADOW_PENDING
};

#define SCOREAI_INLINE_MAX   16384u   /* largest inline input or output */

/* invoke flags */
#define SCOREAI_F_PARTIAL_OK 0x1u     /* accept a partial result at the deadline */
#define SCOREAI_F_IN_DOMAIN  0x2u     /* refuse (SCOREAI_EDOMAIN) an input outside the
                                         model's trained domain instead of answering */

/* Operating-domain monitor bits in scoreai_result_t.monitor */
#define SCOREAI_MON_CHECKED  0x1u     /* the model has a monitor and it checked this input */
#define SCOREAI_MON_BOUNDS   0x2u     /* a value outside what the model saw in training */
#define SCOREAI_MON_NOVEL    0x4u     /* the input is unlike the training data (novelty > 1) */

/* domains */
#define SCOREAI_DOMAIN_SAFETY 1
#define SCOREAI_DOMAIN_QM     2

typedef struct scoreai_conn *scoreai_t;
typedef uint32_t scoreai_session_t;

/* Shared input buffer. QNX: anonymous shared memory passed to the service as
 * a single-use handle bound to the service PID. Linux: sealed memfd. */
typedef struct {
    void    *base;
    size_t   size;
    int      fd;
    int      sealed;
} scoreai_buf_t;

typedef struct {
    const void          *input;        /* inline input (ignored if input_buf)  */
    size_t               input_size;
    const scoreai_buf_t *input_buf;    /* optional shared buffer for large inputs */
    void                *output;
    size_t               output_capacity;
    uint64_t             deadline_ns;  /* absolute CLOCK_MONOTONIC, 0 = none */
    uint32_t             flags;        /* SCOREAI_F_* */
} scoreai_request_t;

typedef struct {
    int       status;          /* SCOREAI_E* (same as the return value)    */
    size_t    output_size;     /* valid output bytes (also for EPARTIAL)    */
    uint64_t  latency_ns;      /* time inside the runtime                   */
    uint64_t  queue_ns;        /* time waiting for a QM worker              */
    uint64_t  total_ns;        /* client-side round trip                    */
    uint32_t  progress;        /* tokens generated / layers run             */
    uint32_t  domain;
    int32_t   served_prio;     /* priority it ran at inside the service, -1 if it never ran */
    uint64_t  cpu_ns;          /* CPU time the runtime used (thread CPU clock) */
    uint32_t  monitor;         /* SCOREAI_MON_*: was the input like the training data? */
    float     novelty;         /* novelty score / threshold (above 1: unlike it); 0 if none */
    char      monitor_detail[64]; /* what was outside, e.g. "ego_speed 41.20 m/s above
                                     the trained 35.08"; "" when inside */
} scoreai_result_t;

typedef struct {
    char      version[32];
    char      runtime[48];
    uint32_t  domain;
    uint32_t  input_bytes;
    uint32_t  output_bytes;
} scoreai_model_info_t;

typedef struct {
    uint32_t  proto_version;
    int32_t   server_pid;
    uint32_t  models_loaded, sessions, connections, qm_queue_depth, qm_workers, dev_mode;
    uint64_t  uptime_ns;
    uint64_t  invokes, ok, timeouts, partials, cancels, denials, errors;
    char      os[16];
    char      backends[96];
    char      qm_sched[96];
    char      access[64];      /* access control in force */
    uint32_t  supervised;      /* 1 when a supervisor restarts the service if it dies */
    uint32_t  restarts;        /* how often it has been restarted */
    char      version[16];     /* service version, e.g. "0.3.0" */
    char      safety_gate[64]; /* who may open safety-domain sessions */
    uint32_t  abilities_locked;/* abilities the service gave up for good after start-up (QNX) */
    char      last_crash[128]; /* black box: what the previous instance was doing when it
                                  died, "" if it did not crash */
} scoreai_status_t;

typedef struct {
    char      name[64];
    char      version[32];
    char      runtime[48];
    uint32_t  domain, sessions, busy;
    uint64_t  invokes, ok, timeouts, partials, cancels, errors;
    uint64_t  p50_ns, p99_ns, max_ns, last_ns;
    uint64_t  model_bytes;
    uint64_t  cpu_ns;          /* total CPU time of this model's runtime */
    int32_t   last_prio;       /* priority its last request ran at, -1 if none */
    int32_t   last_client_prio;/* that request's client priority */
    uint32_t  monitored;       /* 1 if the model carries an operating-domain monitor */
    uint32_t  mon_enforce;     /* 1 if out-of-domain inputs are refused for every client */
    uint64_t  mon_checked, mon_bounds, mon_novel, mon_refused;
    char      mon_last[64];    /* the latest out-of-domain detail */
} scoreai_model_stats_t;

typedef struct {
    char      name[64];
    char      version[32];
    uint32_t  state;           /* 1 registered, 2 verified, 3 active, 4 inactive */
    uint32_t  lkg;             /* approved last-known-good */
    char      runtime[48];
    char      key_id[20];
} scoreai_pkg_info_t;

/* ---- connection -------------------------------------------------------- */
/* path NULL: QNX "/dev/score/aip"; Linux $SCOREAI_SOCKET or "/tmp/scoreai.sock" */
int  scoreai_open(scoreai_t *conn, const char *path);
void scoreai_close(scoreai_t conn);
int  scoreai_status(scoreai_t conn, scoreai_status_t *st);

/* ---- models ------------------------------------------------------------ */
/* Load the active, verified version of a package (S-CORE Load semantics).
 * constraint: NULL or "*", "=X.Y.Z", ">=X.Y.Z", "^X.Y.Z". pkg_err optional. */
int  scoreai_load(scoreai_t conn, const char *name, const char *constraint,
                  scoreai_session_t *sess, scoreai_model_info_t *info, int *pkg_err);
/* Developer mode: load an unsigned model straight from a backend path.
 * Needs the service started with -D and the "admin" permission. */
int  scoreai_load_dev(scoreai_t conn, const char *runtime, const char *path,
                      const char *label, int domain, scoreai_session_t *sess);
int  scoreai_unload(scoreai_t conn, scoreai_session_t sess);

/* ---- inference --------------------------------------------------------- */
/* Synchronous request with an optional deadline. On QNX the deadline is
 * enforced by the kernel: TimerTimeout() unblocks the call and the service
 * gets an unblock pulse and cancels the job. Returns the status code. */
int  scoreai_invoke(scoreai_t conn, scoreai_session_t sess,
                    const scoreai_request_t *req, scoreai_result_t *res);
/* Cancel the request in flight on a session you own (from another thread). */
int  scoreai_cancel(scoreai_t conn, scoreai_session_t sess);

/* ---- shared input buffers --------------------------------------------- */
int  scoreai_buf_alloc(scoreai_t conn, size_t size, scoreai_buf_t *buf);
int  scoreai_buf_seal(scoreai_t conn, scoreai_buf_t *buf);  /* after writing input */
void scoreai_buf_free(scoreai_t conn, scoreai_buf_t *buf);

/* ---- model package lifecycle (S-CORE ai_platform PR #19) -------------- */
int  scoreai_pkg_register(scoreai_t conn, const char *pkg_dir,
                          char *name, size_t name_len, char *version, size_t ver_len,
                          int *pkg_err);
int  scoreai_pkg_verify(scoreai_t conn, const char *name, const char *version, int *pkg_err);
int  scoreai_pkg_activate(scoreai_t conn, const char *name, const char *version, int *pkg_err);
/* What the service said about the last package operation on this connection,
 * e.g. activation's timing admission: "p99 41 us of a 2000 us budget, 300 runs"
 * (empty if nothing). Valid until the next package call on the connection. */
const char *scoreai_pkg_detail(scoreai_t conn);

/* The descriptor of the connection to the service, to learn at once that the
 * service died: on QNX a connection ID, which a channel created with
 * _NTO_CHF_COID_DISCONNECT receives in a _PULSE_CODE_COIDDEATH pulse when
 * the service's channel is destroyed; on Linux a UNIX socket that poll()
 * reports with POLLHUP or POLLRDHUP. It changes when the library reconnects;
 * -1 if not connected. Do not read, write or close it. */
int  scoreai_connection_fd(scoreai_t conn);
int  scoreai_pkg_rollback(scoreai_t conn, const char *name,
                          char *version, size_t ver_len, int *pkg_err);
int  scoreai_pkg_approve(scoreai_t conn, const char *name, const char *version, int *pkg_err);
/* Delete a version from the store to free space on a small target (upstream
 * finding F6). Refused (SCOREAI_PKG_VERSION_IN_USE) for the active version
 * and the one a rollback would select now. A removed version that verified
 * can be registered again only with the same bytes. SCOREAI_ENOSYS when the
 * service does not know the operation (before 0.6.10). */
int  scoreai_pkg_remove(scoreai_t conn, const char *name, const char *version, int *pkg_err);
/* Shadow mode: run a verified version that is not active on copies of the
 * active version's requests, on a QM worker, without ever answering, and
 * compare its answers with the active version's. The copy is taken after the
 * active version answered, so no request waits for the shadow; a full queue
 * drops the frame and counts it. version "-" stops it; activating the
 * version stops it too. A deployment rule shadow_frames=N holds back the
 * activation of a new version until it has run in shadow on N frames
 * (SCOREAI_PKG_SHADOW_PENDING); the first version and a rollback are never
 * held back. SCOREAI_ENOSYS when the service is older than 0.6.18. */
int  scoreai_pkg_shadow(scoreai_t conn, const char *name, const char *version, int *pkg_err);
typedef struct {
    int      watching;         /* still running on the requests */
    char     version[32];      /* the shadow */
    char     against[32];      /* the active version it was compared with */
    uint64_t frames;           /* compared: agree + differ */
    uint64_t agree, differ;
    uint64_t dropped;          /* copies not taken: the queue was full */
    uint64_t errors;           /* frames the shadow did not run to the end */
    uint32_t queued;           /* frames waiting for a QM worker now */
    uint32_t p99_us;           /* the shadow's run time, latest 256 frames */
    uint32_t classes;          /* outputs compared by their largest score; 0: byte for byte */
    float    max_diff;         /* the largest score difference seen */
    uint32_t matrix[8][8];     /* [active version's class][shadow's class], when classes > 0 */
} scoreai_shadow_report_t;
int  scoreai_pkg_shadow_report(scoreai_t conn, const char *name, scoreai_shadow_report_t *r, int *pkg_err);
int  scoreai_pkg_list(scoreai_t conn, uint32_t index, scoreai_pkg_info_t *info, uint32_t *count);

/* ---- metrics ----------------------------------------------------------- */
int  scoreai_model_stats(scoreai_t conn, uint32_t index,
                         scoreai_model_stats_t *st, uint32_t *count);

/* ---- utilities --------------------------------------------------------- */
/* How often this connection reopened the service and restored its sessions
 * after the service went away (a crash and a supervised restart). */
uint32_t    scoreai_reconnects(scoreai_t conn);

/* Versions. scoreai_version() is this library's (SCOREAI_VERSION_STRING);
 * scoreai_server_version() is what the service said in the handshake
 * scoreai_open() makes, or "" if it never answered. */
const char *scoreai_version(void);
const char *scoreai_server_version(scoreai_t conn);

/* ---- asynchronous requests (QNX only; SCOREAI_ENOSYS elsewhere) -------
 * Start a request and return at once with a ticket. When it ends, the
 * service delivers `event`: typically a pulse to one of your channels
 * (SIGEV_PULSE_INIT). Make it updateable (SIGEV_MAKE_UPDATEABLE) and the
 * pulse's value is the ticket. The library registers the event for this
 * connection (MsgRegisterEvent), so no other server can send it. Then
 * collect the result once with scoreai_collect(): SCOREAI_EBUSY means not
 * finished yet. Input must be inline (no shared-memory buffer). One request
 * per session at a time, as for scoreai_invoke(). */
struct sigevent;
int scoreai_invoke_async(scoreai_t conn, scoreai_session_t sess, const scoreai_request_t *req,
                         const struct sigevent *event, uint32_t *ticket);
int scoreai_collect(scoreai_t conn, uint32_t ticket, void *output, size_t output_capacity,
                    scoreai_result_t *res);

uint64_t    scoreai_clock_ns(void);
uint64_t    scoreai_deadline_from_ms(uint32_t ms);
uint64_t    scoreai_deadline_from_us(uint64_t us);
const char *scoreai_strerror(int code);
const char *scoreai_pkg_strerror(int pkg_err);
const char *scoreai_pkg_state_name(uint32_t state);

#ifdef __cplusplus
}
#endif
#endif /* SCOREAI_H */
