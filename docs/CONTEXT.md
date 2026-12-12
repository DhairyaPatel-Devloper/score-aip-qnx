# Project Context — score-aip-qnx

> Complete reference for any AI agent or developer working on this project.
> Read this file first. It contains everything you need to understand,
> build, test and extend this project.

---

## 1. What This Project Is

score-aip-qnx is a **QNX 8.0 resource manager** that implements the
Eclipse S-CORE AI Platform specification. It provides a centralized AI
inference service at `/dev/score/aip` where any process on the system can:

- **Load** AI models at runtime
- **Invoke** inference with hard real-time deadlines
- **Cancel** jobs that exceed their deadline (automatically, via kernel)
- **Share** data with zero-copy sealed shared memory

This is the **first working implementation** of the S-CORE AI Platform
spec. The spec was published by Eclipse S-CORE (Mercedes-Benz, BMW, Bosch)
but marked every technical detail as an open issue with no code.

**Hackathon:** QNX Global Hackathon 2026 (Devpost)
**Category:** Open-Source Contribution & Ports + Best Use of QNX-specific Technologies
**Repo:** github.com/DhairyaPatel-Devloper/score-aip-qnx
**License:** Apache-2.0
**Authors:** Dhairya Patel, Harsh

---

## 2. Why It Matters

A self-driving car runs multiple AI models concurrently — pedestrian
detection, route planning, sign reading. Each model needs an answer
within a strict deadline or safety is compromised.

Without this service: each app links its own inference runtime, causing
duplication, priority inversion, and no central policy enforcement.

With this service: one process manages all models, enforces deadlines
via QNX kernel primitives, and ensures the highest-priority client
always gets served first.

**Key demo result:** A 2000ms model given a 200ms deadline is cancelled
at ~208ms (not 2000ms). The QNX kernel sends an unblock pulse, and the
service cancels the backend job within milliseconds.

---

## 3. Technical Architecture

### 3.1 System Diagram

```
┌──────────────┐    ┌──────────────┐
│ perception   │    │ llm-planner  │    ← Client processes
│ (50ms model) │    │ (2000ms)     │
└──────┬───────┘    └──────┬───────┘
       │  devctl()         │  devctl()
       ▼                   ▼
┌─────────────────────────────────────┐
│         /dev/score/aip              │
│  ┌──────────────────────────────┐   │
│  │  Thread Pool (2–8 workers)   │   │
│  ├──────────────────────────────┤   │
│  │ devctl     │ unblock handler │   │
│  │ handler    │ (cancel by      │   │
│  │            │  rcvid)         │   │
│  ├────────────┴─────────────────┤   │
│  │  secpol    │ Model Manager   │   │
│  │  check     │ (16 slots,      │   │
│  │  type_id   │  per-PID owner) │   │
│  ├────────────┴─────────────────┤   │
│  │  Backend (pluggable)         │   │
│  │  stub | onnxruntime          │   │
│  └──────────────────────────────┘   │
│  QPLMS │ Sealed SHM │ Atomic stats  │
└─────────────────────────────────────┘
```

### 3.2 How Deadline Cancellation Works (The Core Innovation)

This is the most important mechanism. Here is the exact sequence:

1. Client calls `scoreai_invoke()` with `deadline_ns = now + 200ms`
2. Client library arms `TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND|_NTO_TIMEOUT_REPLY, &ev, &timeout_ns)` with `SIGEV_UNBLOCK_INIT`
3. Client calls `devctl(fd, AIP_CMD_INVOKE, ...)` which does `MsgSend` to the resmgr
4. Server worker thread receives the message and starts the backend invoke (sleeps for 2000ms in stub)
5. After 200ms, the client's timer fires
6. Because the channel has `_NTO_CHF_UNBLOCK`, the kernel does NOT unblock the client. Instead it sends an unblock pulse to the server.
7. A second worker thread (from the thread pool) receives the pulse in `aip_unblock()`
8. The unblock handler looks up the in-flight job by `ctp->rcvid` in the model slots
9. It calls `backend->cancel()` which sets `volatile int cancelled = 1`
10. It returns `_RESMGR_NOREPLY` — the first worker will reply when done
11. The first worker's stub backend checks `cancelled` every 10ms in its sleep loop
12. It sees `cancelled=1`, stops sleeping, returns to the model manager
13. The model manager sees the cancel, the devctl handler sets `result = SCOREAI_ETIMEOUT`
14. The first worker replies to the client with ETIMEOUT
15. Total time: ~208ms instead of 2000ms

**Why a thread pool is essential:** With a single thread, the server cannot
process the unblock pulse while it's blocked in the invoke. The pulse waits
in the channel until the invoke finishes — defeating the entire deadline mechanism.

### 3.3 Wire Protocol

8 devctl commands over the resource manager channel:

| Command | Code | Direction | Struct | Bytes |
|---------|------|-----------|--------|-------|
| LOAD | 0x81 | TO+FROM | aip_msg_load_t | 340 |
| UNLOAD | 0x82 | TO+FROM | aip_msg_unload_t | 8 |
| INVOKE | 0x83 | TO+FROM | aip_msg_invoke_t | 72 |
| INVOKE_ASYNC | 0x84 | TO+FROM | aip_msg_invoke_t | 72 |
| CANCEL | 0x85 | TO+FROM | aip_msg_cancel_t | 8 |
| BUF_ALLOC | 0x86 | TO+FROM | aip_msg_buf_t | 20 |
| BUF_FREE | 0x87 | TO+FROM | aip_msg_buf_t | 20 |
| STATUS | 0x88 | FROM | aip_msg_status_t | 24 |

**CRITICAL:** UNLOAD and CANCEL must use `__DIOTF` (bidirectional), not `__DIOT`
(to-only). Using `__DIOT` means devctl never copies the result field back to the
client, silently returning success for every operation. This was a real bug that
took hours to find. See docs/EXPERIENCE.md.

### 3.4 Error Codes

| Code | Value | Meaning |
|------|-------|---------|
| SCOREAI_EOK | 0 | Success |
| SCOREAI_ETIMEOUT | -1 | Deadline expired |
| SCOREAI_EDENIED | -2 | Security policy denied |
| SCOREAI_ENOMODEL | -3 | Model not loaded |
| SCOREAI_EBUSY | -4 | Slot occupied |
| SCOREAI_EBACKEND | -5 | Backend error |
| SCOREAI_EINVAL | -6 | Invalid argument |
| SCOREAI_ECANCEL | -7 | Cancelled |
| SCOREAI_EINTERNAL | -8 | Internal error |

### 3.5 Security Model (3 Layers)

**Layer 1 — secpol (type-based):**
- `dlopen("libsecpol.so")` at first use
- `secpol_check_permission(type_id, "scoreai", action)`
- `type_id` from `_msg_info` — set by kernel, unforgeable
- Fail-open by default (dev/QEMU); `-s` flag for fail-closed

**Layer 2 — Per-process ownership:**
- `_msg_info.pid` recorded at model load
- Unload/invoke/cancel check `owner_pid == caller_pid`
- Cross-process access returns EPERM (via devctl return value, not data field)

**Layer 3 — Input validation:**
- `msg->i.nbytes` checked against expected struct size → EINVAL
- Empty name/path rejected at load
- Stub delay clamped 0–10000ms

### 3.6 Sealed Shared Memory

Zero-copy data transfer between client and service:

1. `shm_open()` + `ftruncate()` + `mmap()` — create buffer
2. Write input data into the mapped memory
3. `mprotect(ptr, size, PROT_READ)` — seal (read-only)
4. Pass handle via devctl `input_shm` field — zero-copy to service
5. `shm_revoke(handle)` — invalidate after use (QNX 8.0 only)
6. `munmap()` + `close()` — free

QNX 8.0 extensions (`shm_create_handle`, `SHMCTL_SEAL`, `shm_revoke`) used
when available. POSIX fallback for QEMU/dev.

### 3.7 QPLMS (Crash Recovery)

- `dlopen("libqplms.so")` — optional, graceful fallback
- `qplms_register("score-aip", 0)` at startup
- `qplms_heartbeat()` for periodic health checks
- `qplms_unregister()` on clean shutdown
- If service crashes, QPLMS restarts it automatically
- Not available in QEMU — logs "QPLMS not available (OK for dev/QEMU)"

### 3.8 Backend Plugin Interface

```c
typedef struct aip_backend_ops {
    const char *name;         // "stub" or "onnxruntime"
    int   (*init)(void **priv);
    void  (*fini)(void *priv);
    int   (*load)(void *priv, const char *path, const char *name,
                  uint32_t max_batch, void **model_priv);
    void  (*unload)(void *priv, void *model_priv);
    int   (*invoke)(void *priv, void *model_priv,
                    const void *input, size_t in_size,
                    void *output, size_t out_cap, size_t *out_size);
    int   (*cancel)(void *priv, void *model_priv);
} aip_backend_ops_t;
```

**Stub backend:** `stub:<ms>` path format. Delay clamped 0–10000ms.
Sleeps in 10ms chunks checking `volatile int cancelled`.

**ONNX backend:** `dlopen("libonnxruntime.so")`. Loads .onnx model files.
Currently a scaffold — full ORT integration requires cross-compiling ORT for QNX.

### 3.9 Thread Pool Configuration

```c
thread_pool_attr_t pattr;
pattr.lo_water  = 2;    // minimum idle threads
pattr.hi_water  = 4;    // grow up to this
pattr.increment = 1;    // add one at a time
pattr.maximum   = 8;    // hard cap
```

---

## 4. QNX 8.0 Features Used (For Judges)

| Feature | File | Function/API | Why |
|---------|------|-------------|-----|
| Resource manager | main.c | `dispatch_create()`, `resmgr_attach()` | Standard QNX service |
| Thread pool | main.c | `thread_pool_create()`, `thread_pool_start()` | Concurrent clients |
| Unblock handler | main.c | `io_funcs.unblock`, `_RESMGR_NOREPLY` | Deadline cancel |
| devctl dispatch | main.c | `iofunc_devctl_default()`, `_DEVCTL_DATA()` | Command routing |
| Caller identity | main.c | `ctp->info.pid`, `ctp->info.type_id` | Unforgeable |
| Security policy | aip_secpol.c | `secpol_check_permission()` via `dlopen` | Access control |
| Timer deadline | scoreai.c | `TimerTimeout(CLOCK_MONOTONIC, ...)` | Per-call deadline |
| Unblock event | scoreai.c | `SIGEV_UNBLOCK_INIT(&ev)` | Trigger cancel |
| Timeout flags | scoreai.c | `_NTO_TIMEOUT_SEND \| _NTO_TIMEOUT_REPLY` | Both phases |
| Sealed SHM | aip_shm.c | `shm_open()`, `mprotect(PROT_READ)` | Zero-copy seal |
| SHM handles | aip_shm.c | `shm_create_handle()` (conditional) | IPC transfer |
| SHM revoke | aip_shm.c | `shm_revoke()` (conditional) | Invalidation |
| QPLMS | aip_qplms.c | `qplms_register()` / `qplms_heartbeat()` | Crash recovery |
| Signal safety | main.c | `_exit(0)` in signal handler | Clean shutdown |
| Atomic ops | main.c | `__atomic_fetch_add`, `__atomic_load_n` | Thread-safe stats |
| Priority inherit | (kernel) | Default on `MsgReceive` | Urgent client first |

---

## 5. File Map (31 files, 2346 lines of C)

```
score-aip-qnx/
├── include/                           # Headers
│   ├── scoreai.h          (110 lines) # Public client API
│   ├── aip_proto.h         (85 lines) # Wire protocol (8 devctl commands)
│   ├── aip_model.h         (64 lines) # Model manager + backend interface
│   ├── aip_resmgr.h        (16 lines) # Service context struct
│   ├── aip_secpol.h        (15 lines) # secpol interface
│   ├── aip_shm.h           (50 lines) # Sealed SHM interface
│   └── aip_qplms.h         (31 lines) # QPLMS interface
├── src/                               # Service implementation
│   ├── main.c             (286 lines) # Resmgr, devctl, unblock, thread pool
│   ├── aip_model.c        (255 lines) # Model lifecycle + ownership
│   ├── aip_secpol.c        (64 lines) # secpol via dlopen
│   ├── aip_shm.c          (198 lines) # Sealed shared memory
│   └── aip_qplms.c         (88 lines) # QPLMS via dlopen
├── backend/                           # Inference backends
│   ├── backend_stub.c     (126 lines) # Stub (configurable delay + cancel)
│   └── backend_onnx.c     (226 lines) # ONNX Runtime via dlopen
├── client/                            # Client library
│   └── scoreai.c          (161 lines) # libscoreai.a
├── demo/                              # Test programs
│   ├── demo_deadline.c    (115 lines) # Deadline enforcement (3 tests)
│   ├── demo_secpol.c       (46 lines) # Security policy
│   ├── demo_priority.c     (91 lines) # Priority inheritance
│   ├── demo_fuzz.c        (101 lines) # Red-team fuzz (7 checks)
│   ├── demo_shm.c          (65 lines) # Sealed SHM lifecycle
│   └── demo_stress.c      (153 lines) # Blue-team stress (11 checks)
├── scripts/
│   ├── install.sh                     # One-command build + test
│   ├── qemu_test.sh                   # Automated QEMU test runner
│   └── run_qemu.sh                    # Manual QEMU boot
├── docs/
│   ├── CONTEXT.md                     # THIS FILE — full project context
│   ├── ARCHITECTURE.md                # Architecture overview
│   ├── DEVPOST.md                     # Devpost submission text
│   ├── VIDEO_SCRIPT.md                # 3-min video script
│   ├── CHANGELOG.md                   # All changes in order
│   └── EXPERIENCE.md                  # Lessons learned (mistakes)
├── Makefile                           # Cross-compile with qcc
├── LICENSE                            # Apache-2.0
├── README.md                          # Project documentation
└── .gitignore
```

---

## 6. How to Build and Test

### Prerequisites
- QNX SDP 8.0 (free non-commercial license from qnx.com)
- QEMU 8.x (for testing without hardware)

### Build
```bash
source /path/to/qnx800/qnxsdp-env.sh
make                       # x86_64 (default)
make ARCH=aarch64le        # ARM64 cross-compile
```

### Test in QEMU
```bash
# Automated (builds FAT image, boots QNX, runs demos, ~3 min)
scripts/qemu_test.sh demo_deadline demo_fuzz demo_stress

# One-command build + test
scripts/install.sh
```

### Service usage
```bash
score-aip -b stub -v       # start with stub backend, verbose
score-aip -b onnxruntime -v # start with ONNX Runtime
score-aip -s -v             # strict security mode (fail-closed)
score-aip -V                # print version
```

---

## 7. Product Requirements (PRD Summary)

### Goals
1. Deadline guarantee: 200ms deadline on 2000ms model → cancel at ~208ms ✅
2. Concurrency: thread pool with priority inheritance ✅
3. Security: per-process ownership + secpol + strict mode ✅
4. Zero-copy: sealed shared memory buffers ✅
5. Resilience: QPLMS crash recovery ✅
6. Runs on QNX 8.0: verified in QEMU x86_64, cross-compiled aarch64le ✅
7. Open-source: Apache-2.0, clean repo ✅

### In Scope (delivered)
- Resource manager at /dev/score/aip
- Client library libscoreai.a
- Stub backend + ONNX backend scaffold
- 6 demo programs + automated test runner
- QPLMS, secpol, sealed SHM integration
- Full documentation

### Out of Scope
- Full ONNX Runtime cross-compiled for QNX (scaffold only)
- GPU acceleration
- Async invoke (declared, not implemented)
- ISO 26262 safety certification

---

## 8. Functional Requirements (All 50+ items)

### FR-1: Service Lifecycle — ALL DONE
- Registers at /dev/score/aip
- Accepts -b (backend), -v (verbose), -s (strict), -V (version)
- Handles SIGTERM/SIGINT cleanly
- QPLMS register/unregister
- 16 model slots max

### FR-2: Model Management — ALL DONE
- Load with path, name, max_batch → returns model_id
- Rejects empty path/name (EINVAL)
- Returns EBUSY when 16 slots full
- Records owner PID at load
- Unload checks ownership (EPERM on cross-process)
- Unload returns EBUSY if model is mid-invoke
- Unload returns ENOMODEL for invalid ID

### FR-3: Inference — ALL DONE
- Invoke on loaded model with optional deadline
- Ownership check (EPERM)
- EBUSY if model already busy
- Returns output_size and latency_ns
- Pre-checks deadline before starting
- Returns ETIMEOUT if deadline already expired

### FR-4: Deadline Enforcement — ALL DONE
- Client arms TimerTimeout with SIGEV_UNBLOCK
- Channel uses _NTO_CHF_UNBLOCK
- Unblock handler cancels in-flight job
- Cancellation latency < 50ms after deadline (measured: ~8ms)
- Backend checks cancelled flag every ≤10ms
- Returns SCOREAI_ETIMEOUT to client

### FR-5: Concurrency — ALL DONE
- Thread pool 2–8 workers
- Priority inheritance per worker
- Atomic counters for stats
- Mutex-protected model slots

### FR-6: Security — ALL DONE
- secpol check on every devctl
- Uses _msg_info.type_id (unforgeable)
- Fail-open default, fail-closed with -s
- Per-PID ownership enforcement
- Input size validation (nbytes vs struct size)

### FR-7: Sealed Shared Memory — ALL DONE
- alloc, seal (mprotect), revoke, free
- Max 64 MiB per buffer
- QNX extensions when available, POSIX fallback

### FR-8: Testing — ALL DONE
- demo_deadline: pass/cancel/no-deadline (3 tests)
- demo_secpol: denied operation
- demo_priority: two-thread priority inheritance
- demo_fuzz: 2000 random + ownership (7 checks)
- demo_shm: full sealed SHM lifecycle
- demo_stress: 11-point stress test
- qemu_test.sh: automated QEMU runner

---

## 9. Threat Model

| Attack | Defence | Verified By |
|--------|---------|-------------|
| Truncated devctl payload | nbytes validation → EINVAL | demo_fuzz |
| 2000 random garbage payloads | Service survives | demo_fuzz |
| Cross-process model theft | owner_pid → EPERM | demo_fuzz |
| Priority inversion | Thread pool + kernel inheritance | demo_priority |
| Deadline evasion | 10ms cancel check loop | demo_deadline |
| Resource exhaustion (delay) | Clamp 0–10000ms | Code review |
| No secpol in production | -s flag (fail-closed) | Code review |
| Buffer tampering | mprotect(PROT_READ) seal | demo_shm |
| Fill all model slots | EBUSY at 16 | demo_stress |
| Double unload | Returns error (not crash) | demo_stress |
| Cancel non-busy model | No crash, service alive | demo_stress |
| Already-expired deadline | Immediate ETIMEOUT | demo_stress |
| NULL from calloc | Checked everywhere | Code review |
| next_id overflow | Wraps at UINT32_MAX | Code review |

---

## 10. What Makes This Unique

1. **First S-CORE AI Platform implementation anywhere** — zero existing code
2. **Deep QNX kernel integration** — 15+ QNX-specific APIs, not just "runs on QNX"
3. **Real deadline enforcement** — cooperative cancel via unblock pulse (~208ms, not 2000ms)
4. **Red-team hardened** — 2000 random payloads, ownership attacks, all pass
5. **Blue-team stress tested** — 11-point stress test suite
6. **Production architecture** — pluggable backends, 3-layer security, sealed SHM, QPLMS
7. **~2346 lines of clean C** — no frameworks, pure QNX idiom
8. **Fully automated testing** — one command builds, boots QNX in QEMU, runs all tests
