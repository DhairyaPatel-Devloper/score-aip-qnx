# C client API (/docs/reference/c-api)

Applications link `libscoreai` and include `scoreai.h`. The same calls work against the QNX service (messages to a resource manager) and the Linux one (a UNIX socket). On QNX a connection may be shared by threads; on Linux use one per thread.

```c title="a brake request with a 10 ms deadline"
#include "scoreai.h"

scoreai_t c;
scoreai_session_t s;
scoreai_open(&c, NULL);                         /* /dev/score/aip on QNX */
scoreai_load(c, "perception", "^1.0.0", &s, NULL);
float scan[64], out[4];
scoreai_request_t rq = { .input = scan, .input_size = sizeof scan,
                         .output = out, .output_capacity = sizeof out,
                         .deadline_ns = scoreai_deadline_from_ms(10) };
scoreai_result_t r;
int rc = scoreai_invoke(c, s, &rq, &r);         /* SCOREAI_EOK, or ETIMEOUT at 10 ms */
```

## Connection [#connection]

### scoreai_open [#scoreai_open]

```c
int  scoreai_open(scoreai_t *conn, const char *path);
```

path NULL: QNX "/dev/score/aip"; Linux $SCOREAI_SOCKET or "/tmp/scoreai.sock"

### scoreai_close [#scoreai_close]

```c
void scoreai_close(scoreai_t conn);
```

### scoreai_status [#scoreai_status]

```c
int  scoreai_status(scoreai_t conn, scoreai_status_t *st);
```

## Models [#models]

### scoreai_load [#scoreai_load]

```c
int  scoreai_load(scoreai_t conn, const char *name, const char *constraint,
                  scoreai_session_t *sess, scoreai_model_info_t *info, int *pkg_err);
```

Load the active, verified version of a package (S-CORE Load semantics). constraint: NULL or "*", "=X.Y.Z", "&gt;=X.Y.Z", "^X.Y.Z". pkg_err optional.

### scoreai_load_dev [#scoreai_load_dev]

```c
int  scoreai_load_dev(scoreai_t conn, const char *runtime, const char *path,
                      const char *label, int domain, scoreai_session_t *sess);
```

Developer mode: load an unsigned model straight from a backend path. Needs the service started with -D and the "admin" permission.

### scoreai_unload [#scoreai_unload]

```c
int  scoreai_unload(scoreai_t conn, scoreai_session_t sess);
```

## Inference [#inference]

### scoreai_invoke [#scoreai_invoke]

```c
int  scoreai_invoke(scoreai_t conn, scoreai_session_t sess,
                    const scoreai_request_t *req, scoreai_result_t *res);
```

Synchronous request with an optional deadline. On QNX the deadline is enforced by the kernel: TimerTimeout() unblocks the call and the service gets an unblock pulse and cancels the job. Returns the status code.

### scoreai_cancel [#scoreai_cancel]

```c
int  scoreai_cancel(scoreai_t conn, scoreai_session_t sess);
```

Cancel the request in flight on a session you own (from another thread).

## Shared input buffers [#shared-input-buffers]

### scoreai_buf_alloc [#scoreai_buf_alloc]

```c
int  scoreai_buf_alloc(scoreai_t conn, size_t size, scoreai_buf_t *buf);
```

### scoreai_buf_seal [#scoreai_buf_seal]

```c
int  scoreai_buf_seal(scoreai_t conn, scoreai_buf_t *buf);
```

after writing input

### scoreai_buf_free [#scoreai_buf_free]

```c
void scoreai_buf_free(scoreai_t conn, scoreai_buf_t *buf);
```

## Model package lifecycle (S-CORE ai_platform PR #19) [#model-package-lifecycle-s-core-ai_platform-pr-19]

### scoreai_pkg_register [#scoreai_pkg_register]

```c
int  scoreai_pkg_register(scoreai_t conn, const char *pkg_dir,
                          char *name, size_t name_len, char *version, size_t ver_len,
                          int *pkg_err);
```

### scoreai_pkg_verify [#scoreai_pkg_verify]

```c
int  scoreai_pkg_verify(scoreai_t conn, const char *name, const char *version, int *pkg_err);
```

### scoreai_pkg_activate [#scoreai_pkg_activate]

```c
int  scoreai_pkg_activate(scoreai_t conn, const char *name, const char *version, int *pkg_err);
```

### scoreai_pkg_detail [#scoreai_pkg_detail]

```c
const char *scoreai_pkg_detail(scoreai_t conn);
```

What the service said about the last package operation on this connection, e.g. activation's timing admission: "p99 41 us of a 2000 us budget, 300 runs" (empty if nothing). Valid until the next package call on the connection.

### scoreai_connection_fd [#scoreai_connection_fd]

```c
int  scoreai_connection_fd(scoreai_t conn);
```

The descriptor of the connection to the service, to learn at once that the service died: on QNX a connection ID, which a channel created with _NTO_CHF_COID_DISCONNECT receives in a _PULSE_CODE_COIDDEATH pulse when the service's channel is destroyed; on Linux a UNIX socket that poll() reports with POLLHUP or POLLRDHUP. It changes when the library reconnects; -1 if not connected. Do not read, write or close it.

### scoreai_pkg_rollback [#scoreai_pkg_rollback]

```c
int  scoreai_pkg_rollback(scoreai_t conn, const char *name,
                          char *version, size_t ver_len, int *pkg_err);
```

### scoreai_pkg_approve [#scoreai_pkg_approve]

```c
int  scoreai_pkg_approve(scoreai_t conn, const char *name, const char *version, int *pkg_err);
```

### scoreai_pkg_remove [#scoreai_pkg_remove]

```c
int  scoreai_pkg_remove(scoreai_t conn, const char *name, const char *version, int *pkg_err);
```

Delete a version from the store to free space on a small target (upstream finding F6). Refused (SCOREAI_PKG_VERSION_IN_USE) for the active version and the one a rollback would select now. A removed version that verified can be registered again only with the same bytes. SCOREAI_ENOSYS when the service does not know the operation (before 0.6.10).

### scoreai_pkg_shadow [#scoreai_pkg_shadow]

```c
int  scoreai_pkg_shadow(scoreai_t conn, const char *name, const char *version, int *pkg_err);
```

Shadow mode: run a verified version that is not active on copies of the active version's requests, on a QM worker, without ever answering, and compare its answers with the active version's. The copy is taken after the active version answered, so no request waits for the shadow; a full queue drops the frame and counts it. version "-" stops it; activating the version stops it too. A deployment rule shadow_frames=N holds back the activation of a new version until it has run in shadow on N frames (SCOREAI_PKG_SHADOW_PENDING); the first version and a rollback are never held back. SCOREAI_ENOSYS when the service is older than 0.6.18.

### scoreai_pkg_shadow_report [#scoreai_pkg_shadow_report]

```c
int  scoreai_pkg_shadow_report(scoreai_t conn, const char *name, scoreai_shadow_report_t *r, int *pkg_err);
```

### scoreai_pkg_list [#scoreai_pkg_list]

```c
int  scoreai_pkg_list(scoreai_t conn, uint32_t index, scoreai_pkg_info_t *info, uint32_t *count);
```

## Metrics [#metrics]

### scoreai_model_stats [#scoreai_model_stats]

```c
int  scoreai_model_stats(scoreai_t conn, uint32_t index,
                         scoreai_model_stats_t *st, uint32_t *count);
```

## Utilities [#utilities]

### scoreai_reconnects [#scoreai_reconnects]

```c
uint32_t    scoreai_reconnects(scoreai_t conn);
```

How often this connection reopened the service and restored its sessions after the service went away (a crash and a supervised restart).

### scoreai_version [#scoreai_version]

```c
const char *scoreai_version(void);
```

Versions. scoreai_version() is this library's (SCOREAI_VERSION_STRING); scoreai_server_version() is what the service said in the handshake scoreai_open() makes, or "" if it never answered.

### scoreai_server_version [#scoreai_server_version]

```c
const char *scoreai_server_version(scoreai_t conn);
```

### scoreai_invoke_async [#scoreai_invoke_async]

```c
int scoreai_invoke_async(scoreai_t conn, scoreai_session_t sess, const scoreai_request_t *req,
                         const struct sigevent *event, uint32_t *ticket);
```

### scoreai_collect [#scoreai_collect]

```c
int scoreai_collect(scoreai_t conn, uint32_t ticket, void *output, size_t output_capacity,
                    scoreai_result_t *res);
```

### scoreai_clock_ns [#scoreai_clock_ns]

```c
uint64_t    scoreai_clock_ns(void);
```

### scoreai_deadline_from_ms [#scoreai_deadline_from_ms]

```c
uint64_t    scoreai_deadline_from_ms(uint32_t ms);
```

### scoreai_deadline_from_us [#scoreai_deadline_from_us]

```c
uint64_t    scoreai_deadline_from_us(uint64_t us);
```

### scoreai_strerror [#scoreai_strerror]

```c
const char *scoreai_strerror(int code);
```

### scoreai_pkg_strerror [#scoreai_pkg_strerror]

```c
const char *scoreai_pkg_strerror(int pkg_err);
```

### scoreai_pkg_state_name [#scoreai_pkg_state_name]

```c
const char *scoreai_pkg_state_name(uint32_t state);
```

## Types [#types]

### scoreai_buf_t [#scoreai_buf_t]

Shared input buffer. QNX: anonymous shared memory passed to the service as a single-use handle bound to the service PID. Linux: sealed memfd.

<TypeTable type={{"base":{"type":"void*","description":" "},"size":{"type":"size_t","description":" "},"fd":{"type":"int","description":" "},"sealed":{"type":"int","description":" "}}} />

### scoreai_request_t [#scoreai_request_t]

<TypeTable type={{"void          *input":{"type":"const","description":"inline input (ignored if input_buf)"},"input_size":{"type":"size_t","description":" "},"scoreai_buf_t *input_buf":{"type":"const","description":"optional shared buffer for large inputs"},"output":{"type":"void*","description":" "},"output_capacity":{"type":"size_t","description":" "},"deadline_ns":{"type":"uint64_t","description":"absolute CLOCK_MONOTONIC, 0 = none"},"flags":{"type":"uint32_t","description":"SCOREAI_F_*"}}} />

### scoreai_result_t [#scoreai_result_t]

<TypeTable />

### scoreai_model_info_t [#scoreai_model_info_t]

<TypeTable type={{"version":{"type":"char[32]","description":" "},"runtime":{"type":"char[48]","description":" "},"domain":{"type":"uint32_t","description":" "},"input_bytes":{"type":"uint32_t","description":" "},"output_bytes":{"type":"uint32_t","description":" "}}} />

### scoreai_status_t [#scoreai_status_t]

<TypeTable />

### scoreai_model_stats_t [#scoreai_model_stats_t]

<TypeTable />

### scoreai_pkg_info_t [#scoreai_pkg_info_t]

<TypeTable type={{"name":{"type":"char[64]","description":" "},"version":{"type":"char[32]","description":" "},"state":{"type":"uint32_t","description":"1 registered, 2 verified, 3 active, 4 inactive"},"lkg":{"type":"uint32_t","description":"approved last-known-good"},"runtime":{"type":"char[48]","description":" "},"key_id":{"type":"char[20]","description":" "}}} />

### scoreai_shadow_report_t [#scoreai_shadow_report_t]

<TypeTable type={{"watching":{"type":"int","description":"still running on the requests"},"version":{"type":"char[32]","description":"the shadow"},"against":{"type":"char[32]","description":"the active version it was compared with"},"frames":{"type":"uint64_t","description":"compared: agree + differ"},"agree":{"type":"uint64_t","description":" "},"differ":{"type":"uint64_t","description":" "},"dropped":{"type":"uint64_t","description":"copies not taken: the queue was full"},"errors":{"type":"uint64_t","description":"frames the shadow did not run to the end"},"queued":{"type":"uint32_t","description":"frames waiting for a QM worker now"},"p99_us":{"type":"uint32_t","description":"the shadow's run time, latest 256 frames"},"classes":{"type":"uint32_t","description":"outputs compared by their largest score; 0: byte for byte"},"max_diff":{"type":"float","description":"the largest score difference seen"},"matrix":{"type":"uint32_t[8]","description":"[active version's class][shadow's class], when classes > 0"}}} />

## Status codes [#status-codes]

Every call returns one of these; `scoreai_strerror()` names it.

| Code | Value | Meaning |
|---|---|---|
| `SCOREAI_EOK` | 0 | success |
| `SCOREAI_ETIMEOUT` | -1 | deadline reached, no result |
| `SCOREAI_EDENIED` | -2 | refused by the access policy |
| `SCOREAI_ENOMODEL` | -3 | no such session / model |
| `SCOREAI_EBUSY` | -4 | session already has a request in flight, or quota |
| `SCOREAI_EBACKEND` | -5 | runtime failed |
| `SCOREAI_EINVAL` | -6 | bad argument |
| `SCOREAI_ECANCEL` | -7 | cancelled (explicit cancel or disconnect) |
| `SCOREAI_EINTERNAL` | -8 | service or transport failure |
| `SCOREAI_EPARTIAL` | -9 | deadline reached, partial result returned |
| `SCOREAI_EVERIFY` | -10 | package lifecycle refused; see pkg error |
| `SCOREAI_ENOSYS` | -11 | not supported by this build |
| `SCOREAI_EUNAVAIL` | -12 | service gone (crashed or restarting); the next call reopens it and restores sessions |
| `SCOREAI_EDOMAIN` | -14 | input outside the model's trained domain, refused (SCOREAI_F_IN_DOMAIN or the deployment rule) |
| `SCOREAI_EVERSION` | -13 | client and service speak different protocol versions (see scoreai_server_version()) |

## Package lifecycle errors [#package-lifecycle-errors]

The names come from the Eclipse S-CORE AI Model Package draft (ai_platform PR #19); the last three are score-aip's own. `scoreai_pkg_strerror()` names them.

- `SCOREAI_PKG_OK`
- `SCOREAI_PKG_INVALID_PACKAGE`
- `SCOREAI_PKG_IDENTITY_CONFLICT`
- `SCOREAI_PKG_STORAGE_ERROR`
- `SCOREAI_PKG_NOT_FOUND`
- `SCOREAI_PKG_SIGNATURE_INVALID`
- `SCOREAI_PKG_HASH_MISMATCH`
- `SCOREAI_PKG_RUNTIME_INCOMPATIBLE`
- `SCOREAI_PKG_NOT_VERIFIED`
- `SCOREAI_PKG_NO_ROLLBACK_TARGET`
- `SCOREAI_PKG_ROLLBACK_FORBIDDEN`
- `SCOREAI_PKG_NO_ACTIVE_VERSION`
- `SCOREAI_PKG_VERSION_UNSATISFIED`
- `SCOREAI_PKG_INVALID_ARGUMENT`
- `SCOREAI_PKG_BUDGET_EXCEEDED`
- `SCOREAI_PKG_VERSION_IN_USE`
- `SCOREAI_PKG_SHADOW_PENDING`