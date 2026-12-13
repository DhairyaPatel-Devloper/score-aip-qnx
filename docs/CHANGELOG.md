# Changelog — score-aip-qnx

All changes in chronological order. Each entry shows the issue, branch,
PR, what changed, and what was tested.

---

## 2026-12-13: v0.3.0, crash recovery (branch `harsh/v0.3-automotive`)

v0.2 was merged into `main` (PR #57), and our review of the S-CORE package
draft was posted on eclipse-score/ai_platform PR #19.

### Added
- **Supervisor** (`score-aip -W`, `core/aip_supervise.c`): runs the service
  as a child and restarts it when it dies; status, the CLI and
  `/dev/score/status` report supervision and restarts.
- **Reconnect in the client library**: a call that finds the service gone
  returns the new `SCOREAI_EUNAVAIL` at once; the next call reopens it and
  replays every session's load, so handles stay valid.
  `scoreai_reconnects()` counts it.
- **`demo_restart`**: SIGKILL the service while perception runs at 200 Hz
  and measure the gap (Linux: 6 ms).
- **Crash test in the drive scenario** (`demo_drive -K t`): the dashboard
  shows the kill, the recovery time and the fail-safe frames (Linux: back in
  30 ms, one frame, no miss, no collision). `scoreai crash` does the same on
  demand in the live demo.
- **Where the time goes**: each answer split into time in the model and the
  trip through the service (Linux: 14 us and 58 us at the median).
- **Priority-inheritance mutexes** for the core and the metrics (QNX's
  default, now asked for explicitly so Linux does it too).
- **Asynchronous requests (QNX)**: `scoreai_invoke_async()` returns a
  ticket at once; the end of the request is a pulse of a secure event the
  library registered with `MsgRegisterEvent()`, with the ticket as its value;
  `scoreai_collect()` fetches the result. `demo_async` runs a 50 Hz safety
  loop and two LLM requests on one thread, on a channel with
  `_NTO_CHF_FIXED_PRIORITY`.
- **Spatial isolation**: `-Q cpu=N` confines the QM (LLM) workers to CPU N
  with a `ThreadCtl()` runmask on QNX (thread affinity on Linux); the QNX run
  and live demo use CPU 1, leaving CPU 0 to the safety path.

### Changed
- e2e, the QNX run, the Linux demo and the QNX live demo start the service
  supervised. The QNX run saves the live status file mid-drive, crashes the
  service at 38 s and runs `demo_restart` last.
- The Pages workflow skips its deploy until Pages is enabled.

### Tested
- `make test`, `make sanitize`, `make tsan`, `make qnx-check` locally and in
  GitHub Actions, each including both crash tests.

---

## 2026-12-13: v0.2.0, Automotive & Mobility (branch `harsh/v0.2-automotive`, PR #57)

A rewrite around the Eclipse S-CORE AI Platform: real models, the package
lifecycle, criticality domains, and QNX mechanisms used the way QNX intends.

### Added
- **Core** (`core/`): connections, sessions, signed models, jobs; safety jobs
  inline at the client's priority, QM jobs on budgeted workers; cancellation
  by key; per-model metrics.
- **Package store** (`core/aip_pkg.c`): S-CORE PR #19 manifest and lifecycle
  (register, verify, activate, approve, rollback, load), Ed25519 + SHA-256,
  BOM coverage, signed rollback floor.
- **Runtimes**: native MLP (AIPW v1) and native tiny Llama (AIPL v1) with
  deadline checks per layer and per token and partial results.
- **Models**: perception classifier (0.9215 accuracy) and planner LLM
  (0.984 action accuracy), training scripts, signed packages, hostile test
  packages.
- **QNX** (`os/qnx/`): resource manager with deferred `MsgReplyv()`,
  unblock-pulse cancellation, attribute unlock, OCB-to-connection map;
  libsecpol permissions; `SCHED_SPORADIC` QM workers; `trace_logi()` events;
  `devctlv()` + `TimerTimeout()` client; shared-memory handles;
  `/dev/score/status` read handler (`cat` the live service); slogger2 log.
- **CPU accounting**: CPU time per request and per model from the per-thread
  CPU clock, in replies, `scoreai models`, `scoreai plan`,
  `/dev/score/status` and the drive dashboard (QNX 8.0's replacement for
  adaptive partitioning budgets is sporadic scheduling plus these clocks).
- **demo_budget**: the LLM's CPU share, alone and with a priority-5 hog on
  every CPU, from the per-thread CPU clocks. On QNX it checks that the share
  under the hogs is close to the sporadic budget; on Linux it shows the LLM
  starved instead (8% of a core, the real-time throttling remainder).
- **Drive demo decisions**: fast attack, slow release. A more severe class
  acts on the first frame, a milder one after 500 ms of agreement, and the
  car resumes speed only 2 s after a warning (like ACC). Decision changes in
  the 42 s run fell from 63 to 20; the trace records both `cls` and `raw`.
- **Priority proof**: every reply says which priority the request ran at
  inside the service (`sched_curpriority` on QNX); `/dev/score/status` and
  `scoreai models` show `PRIO` and `FROM`; `demo_priority` checks on QNX that
  each request ran at its client's priority.
- **Linux** (`os/linux/`): development server and transport with the same
  contract.
- **Demos**: lifecycle, deadline, priority, shared memory, stress, fuzz (both
  transports), mixed benchmark, access control, and the live drive scenario
  with terminal and browser dashboards (served from the target).
- **Tests and CI**: 297 unit checks, end-to-end suite, drive-scenario checker,
  sanitizers, stub QNX sysroot with `make qnx-check`, GitHub Actions; Pages
  workflow for a replay page.
- **Scripts**: `scripts/qnx_run.sh build|test|live|all`, `scripts/linux_demo.sh`.
- **Docs**: README, architecture, S-CORE mapping, QNX runbook, codelab,
  formats, results, security, policy example, Devpost text, video script,
  roadmap, upstream review with nine findings.

### Fixed (found during this work)
- Linux server: use-after-free when a client disconnects at once, and a
  non-atomic shutdown flag (both found by ThreadSanitizer); a connection leak
  when the executor thread cannot start.
- demo_mixed: non-atomic stop flag (ThreadSanitizer).
- Package registration: a tampered or unverifiable first upload could block
  the genuine package (store poisoning, squatting); identity now binds to an
  authentic copy only, and re-registering repairs a damaged store.
- Build: header dependencies are tracked, so a changed struct can no longer
  leave stale objects.
- `scoreai plan` printed a stray ` ...` line when the deadline left no text
  (found while re-running the codelab).

### Removed
- v0.1 sources: single-model manager, placeholder ONNX backend, the secpol
  call with the wrong signature, unwired shared-memory code, the QPLMS stub.

### Tested
- Linux: `make test`, `make sanitize`, `make tsan`, `make qnx-check`, all
  green locally and in GitHub Actions.
- QNX: `scripts/qnx_run.sh test` on QEMU, results under `results/qnx-*`.

---

## 2026-12-12 (Build Day)

### 1. Initial commit
- **Commit:** 1e5c054
- **What:** Empty repo with Apache-2.0 license and README
- **Created by:** Dhairya (manual on GitHub)

### 2. Core AI Platform service
- **Issues:** #1–#8 (API, resmgr, model manager, stub, secpol, client, demos, build)
- **Commit:** fb46850
- **PR:** First push (all issues closed together)
- **What:** Complete first implementation — 19 files, ~1900 lines
  - scoreai.h: public API with 8 error codes
  - aip_proto.h: 8 devctl commands
  - main.c: single-threaded resource manager
  - aip_model.c: model manager with mutex
  - aip_secpol.c: secpol via dlopen
  - backend_stub.c: configurable delay stub
  - scoreai.c: client library with TimerTimeout
  - demo_deadline.c, demo_secpol.c, demo_priority.c
  - Makefile for qcc (x86_64 + aarch64le)
- **Issue:** Service crashed on first connect (SIGSEGV) → see #15

### 3. Fix SIGSEGV — flatten resmgr
- **Issue:** #15
- **Branch:** (direct fix)
- **PR:** #15, merged
- **Commit:** b2c0d80
- **What:** Removed custom OCB allocator and iofunc_mount_t.
  Replaced with flat resmgr pattern (global g_ctx, single devctl handler).
  Added `mkdir("/dev/score", 0755)` before `resmgr_attach`.
- **Root cause:** Custom OCB allocation with _RESMGR_FLAG_SELF and static
  connect funcs was incompatible with the iofunc defaults.
- **Tested:** Service starts and runs in QEMU. demo_deadline Tests 1-2 pass.
- **Bug found:** Deadline takes 2.2s instead of 200ms (single-threaded server
  can't process unblock pulse while invoke is running)

### 4. Thread pool + real deadline cancellation
- **Issue:** #13
- **Branch:** issue-13/real-deadline-cancel
- **PR:** #16, merged (squash)
- **Commit:** 41da1bd
- **What:**
  - Thread pool (2–8 workers via thread_pool_create)
  - io_funcs.unblock handler: cancel by rcvid
  - invoke_rcvid field in model slot for unblock lookup
  - aip_model_cancel_by_rcvid() function
  - Atomic stats counters
  - Async-signal-safe shutdown handler
  - scripts/qemu_test.sh for automated testing
- **Result:** 2000ms model with 200ms deadline → cancelled at 208ms (was 2.2s)
- **Tested:** QEMU x86_64, demo_deadline all tests pass

### 5. Red-team pass 1 — input validation, ownership, secpol
- **Issue:** #17
- **Branch:** issue-17/red-team-1
- **PR:** #18, merged (squash)
- **Commit:** f0e592e
- **What:**
  - devctl handler validates msg->i.nbytes against struct size
  - Per-process model ownership (owner_pid from _msg_info.pid)
  - -s flag for strict secpol (fail-closed)
  - aip_model_cancel holds lock across backend call (fix use-after-free)
  - Stub delay clamped 0–10000ms
  - Reject empty name/path at load
  - Atomic loads for STATUS counters
  - demo_fuzz.c: 2000-request fuzz + cross-process ownership test
- **Bug found during testing:** memset(&msg->o) clobbers the devctl data area
  because input/output overlay. Fixed by removing the memset.
- **Bug found:** Cross-process ownership check passes (EPERM returned via data
  field, but __DIOT direction means client never reads the data back).
  Workaround: return EPERM directly from the devctl handler.
- **Tested:** QEMU x86_64, all 7 fuzz checks pass

### 6. Sealed shared memory
- **Issue:** #10
- **Branch:** issue-10/sealed-shm
- **PR:** #19, merged (squash)
- **Commit:** b7f6509
- **What:**
  - aip_shm.h + aip_shm.c: alloc, seal, revoke, free
  - QNX path: shm_create_handle + mprotect(PROT_READ) + shm_revoke
  - POSIX fallback: shm_open + mprotect
  - demo_shm.c: full lifecycle demo
  - Max buffer 64 MiB
- **Tested:** QEMU x86_64, demo passes, data integrity verified after seal

### 7. QPLMS crash recovery
- **Issue:** #11
- **Branch:** issue-11/qplms
- **PR:** #20, merged (squash)
- **Commit:** 868192a
- **What:**
  - aip_qplms.h + aip_qplms.c: register, heartbeat, unregister via dlopen
  - Wired into main.c startup and shutdown
  - Graceful fallback when QPLMS absent
- **Tested:** QEMU x86_64, service logs "QPLMS not available" and runs fine

### 8. README update with real output
- **Issue:** #14 (partial)
- **Branch:** issue-14/readme-update
- **PR:** #41, merged (squash)
- **Commit:** aeb5012
- **What:** Real captured QEMU output for deadline, fuzz, SHM demos.
  Architecture diagram updated. QNX feature table with correct file paths.
  Full 26-file project structure. qemu_test.sh usage.
- **Tested:** N/A (documentation only)

### 9. STATUS counters + version flag
- **Issue:** #42
- **Branch:** issue-42/red-team-2
- **PR:** #43, merged (squash)
- **Commit:** 2fd0d0c
- **What:**
  - STATUS now counts busy model slots for active_invokes (was always 0)
  - -V flag prints version
- **Tested:** Build only (small change)

### 10. Architecture doc update
- **Branch:** issue-14/arch-update
- **PR:** #44, merged (squash)
- **Commit:** 25e1aca
- **What:** Full rewrite of ARCHITECTURE.md with deadline cancel sequence,
  thread pool config, 3-layer security, sealed SHM, threat model.

### 11. Devpost text + video script
- **Issue:** #14
- **Branch:** issue-14/devpost-text
- **PR:** #51, merged (squash)
- **Commit:** c11ce3f
- **What:** docs/DEVPOST.md (full submission text) and docs/VIDEO_SCRIPT.md
  (3-minute video script with terminal demo flow)

### 12. ONNX Runtime backend + hardening + CLI
- **Issue:** #9
- **Branch:** issue-9/onnx-backend
- **PR:** #52, merged (squash)
- **Commit:** 7eca06b
- **What:**
  - backend/backend_onnx.c: dlopen-based ORT backend with cancel
  - NULL checks on every calloc (model manager, stub, client)
  - next_id overflow guard (wrap at UINT32_MAX)
  - scripts/install.sh: one-command build/test/status
  - Makefile fixed after scheduled task corruption
- **Tested:** QEMU x86_64, all demos pass

### 13. Blue-team stress test + devctl direction fix
- **Issue:** #53
- **Branch:** issue-53/stress-test
- **PR:** #54, merged (squash)
- **Commit:** 3a97738
- **What:**
  - demo_stress.c: 11-point stress test (slot exhaustion, rapid cancel x10,
    double unload, cancel-when-idle, expired deadline, counters)
  - **CRITICAL FIX:** AIP_CMD_UNLOAD/CANCEL/BUF_FREE changed from __DIOT to
    __DIOTF. The old direction flag meant devctl never copied the result
    field back to the client. Every unload and cancel silently returned
    success regardless of the actual result.
- **Tested:** QEMU x86_64, stress 11/11, fuzz 7/7, deadline 3/3 — ALL PASS
