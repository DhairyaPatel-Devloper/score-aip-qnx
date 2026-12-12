# score-aip-qnx

**First implementation of [Eclipse S-CORE's AI Platform](https://eclipse-score.github.io/score/main/features/ai_platform/) on QNX 8.0**

> Deadline-bound inference with priority inheritance, sealed shared memory, and kernel-enforced access control.

[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![QNX](https://img.shields.io/badge/QNX-8.0-green.svg)](https://www.qnx.com/)
[![S-CORE](https://img.shields.io/badge/Eclipse-S--CORE-orange.svg)](https://eclipse-score.github.io/score/)

## What is this?

The Eclipse S-CORE project (Mercedes-Benz, BMW, Bosch, and others) defines an **AI Platform** feature for safe, deadline-aware ML inference on vehicles. The spec is written but [no implementation exists](https://eclipse-score.github.io/score/main/features/ai_platform/). QNX is listed as "Priority 1" target.

This project is the **first working implementation**, built as a QNX 8.0 resource manager that maps every spec requirement to a QNX kernel primitive:

| S-CORE Spec Requirement | QNX 8.0 Primitive |
|---|---|
| Priority-aware scheduling | Priority inheritance on `MsgReceive()` (default) |
| Deadline-bound `Invoke()` | `TimerTimeout()` + `_NTO_CHF_UNBLOCK` unblock handler |
| Concurrent multi-client | `thread_pool_create()` (2–8 workers) |
| Zero-copy buffers | `shm_open()` + `mprotect(PROT_READ)` seal + `shm_revoke()` |
| Caller identity verification | `_msg_info` → `type_id` / `pid` from kernel |
| Access control | `secpol_check_permission()` custom class |
| Crash recovery | QPLMS registration via `dlopen("libqplms.so")` |

## Architecture

```
┌──────────────┐    ┌──────────────┐
│ perception   │    │ llm-planner  │    ← Client processes
│ (deadline:   │    │ (deadline:   │      (each at its own priority)
│  200ms)      │    │  200ms)      │
└──────┬───────┘    └──────┬───────┘
       │  devctl()         │  devctl()
       │  (priority        │  (priority
       │   inherited)      │   inherited)
       ▼                   ▼
┌─────────────────────────────────────┐
│         /dev/score/aip              │  ← Resource manager
│                                     │
│  ┌──────────────────────────────┐   │
│  │  Thread Pool (2–8 workers)   │   │
│  │  dispatch_block → handler    │   │
│  ├──────────────────────────────┤   │
│  │ devctl     │ unblock handler │   │
│  │ handler    │ (cancel by      │   │
│  │ (LOAD,     │  rcvid when     │   │
│  │  INVOKE,   │  TimerTimeout   │   │
│  │  UNLOAD,   │  fires)         │   │
│  │  STATUS)   │                 │   │
│  ├────────────┴─────────────────┤   │
│  │  secpol    │ Model Manager   │   │
│  │  check     │ (16 slots,      │   │
│  │  type_id   │  per-PID owner) │   │
│  ├────────────┴─────────────────┤   │
│  │  Backend (pluggable)         │   │
│  │  stub (configurable delay)   │   │
│  │  ONNX Runtime (future)       │   │
│  └──────────────────────────────┘   │
│  QPLMS │ Sealed SHM │ Atomic stats  │
└─────────────────────────────────────┘
```

## Demo Output (captured from QNX 8.0 in QEMU)

### Deadline Enforcement

```
# score-aip -b stub -v &
score-aip: starting with backend=stub
score-aip: QPLMS not available (OK for dev/QEMU)
score-aip: listening on /dev/score/aip (backend=stub)

# demo_deadline
=== score-aip-qnx: Deadline Enforcement Demo ===

score-aip: load 'perception' -> id=1 rc=0
Loaded perception     -> model_id=1 (success)
score-aip: load 'llm-planner' -> id=2 rc=0
Loaded llm-planner    -> model_id=2 (success)

--- Test 1: Both models, 200ms deadline ---
  Perception (50ms) should PASS.
  LLM (2000ms) should be CANCELLED at deadline.

score-aip: invoke model=1 lat=54961 us rc=0
  perception:   status=success             latency= 54961 us  output=46 bytes
score-aip: unblock rcvid=... -> job cancelled
score-aip: invoke model=2 lat=208686 us rc=-1
  llm-planner:  status=deadline expired    latency=208686 us  output=0 bytes

--- Test 2: Same models, NO deadline ---
  Both should complete (LLM takes ~2s).

score-aip: invoke model=1 lat=54584 us rc=0
  perception:   status=success             latency= 54584 us  output=46 bytes
score-aip: invoke model=2 lat=2199794 us rc=0
  llm-planner:  status=success             latency=2199794 us  output=46 bytes

=== Demo complete ===
```

**Key result:** The 2000 ms model is cancelled at ~208 ms (not 2200 ms). The unblock handler receives the kernel pulse, cancels the backend job, and the worker replies with ETIMEOUT.

### Red-Team Fuzz Test

```
# demo_fuzz
=== score-aip-qnx: Fuzz / Red-team Regression ===

-- 1. Truncated payloads
  PASS  every command rejects a 4-byte payload with EINVAL
-- 2. Unknown command
  PASS  unknown devctl is rejected
-- 3. Random payloads
  PASS  service alive after 2000 random requests
-- 4. Cross-process ownership
  PASS  parent loads a model
  PASS  other process cannot unload someone else's model (EDENIED)
  PASS  owner can still unload it
  PASS  service alive at end

RESULT: PASS (0 failures)
```

### Sealed Shared Memory

```
# demo_shm
=== score-aip-qnx: Sealed Shared Memory Demo ===

  Allocated 4096-byte buffer (fd=3, handle=0x3)
  Wrote 56 bytes of input data
  Seal: OK (buffer is now read-only)
  Data integrity after seal: PASS (unchanged)
  Handle 0x3 ready for IPC transfer
  Revoked handle
  Freed buffer

=== Sealed SHM Demo complete ===
```

## Quick Start

### Prerequisites

- QNX SDP 8.0 ([free non-commercial license](https://www.qnx.com/getqnx))
- QEMU 8.x (for testing without hardware)

### Build

```bash
# Set up QNX environment
source /path/to/qnx800/qnxsdp-env.sh

# Build for x86_64
make

# Build for ARM64
make ARCH=aarch64le
```

### Run in QEMU

```bash
# Automated test (builds FAT image, boots QEMU, runs demos)
scripts/qemu_test.sh demo_deadline demo_fuzz demo_shm

# Or manually:
# 1. Build a QNX image
mkqnximage --type=qemu --arch=x86_64 --build

# 2. Boot QEMU (see scripts/run_qemu.sh)
# 3. Copy binaries from FAT drive to /data/bin/
# 4. Start the service
/data/bin/score-aip -b stub -v &

# 5. Run a demo
/data/bin/demo_deadline
```

## QNX-Specific Files and Functions

For hackathon judges — here's where QNX 8.0 features are used:

| File | QNX Feature | Function/API |
|---|---|---|
| `src/main.c:200-210` | Resource manager registration | `dispatch_create()`, `resmgr_attach()` |
| `src/main.c:230-250` | Multi-threaded service | `thread_pool_create()`, `thread_pool_start()` |
| `src/main.c:170-185` | Deadline cancel (unblock handler) | `io_funcs.unblock`, `_RESMGR_NOREPLY` |
| `src/main.c:50-70` | devctl command dispatch | `iofunc_devctl_default()`, `_DEVCTL_DATA()` |
| `src/main.c:85-90` | Unforgeable caller identity | `ctp->info.pid`, `ctp->info.type_id` |
| `src/aip_secpol.c:35-55` | Security policy checking | `secpol_check_permission(type_id, ...)` via `dlopen` |
| `client/scoreai.c:100-110` | Per-call deadline arming | `TimerTimeout(CLOCK_MONOTONIC, ...)` |
| `client/scoreai.c:105` | Unblock event | `SIGEV_UNBLOCK_INIT(&ev)` |
| `client/scoreai.c:107` | Timeout flags | `_NTO_TIMEOUT_SEND \| _NTO_TIMEOUT_REPLY` |
| `src/aip_shm.c:50-80` | Sealed shared memory | `shm_open()`, `mprotect(PROT_READ)` (seal) |
| `src/aip_shm.c:85-95` | Handle transfer for IPC | `shm_create_handle()` (when available) |
| `src/aip_shm.c:100-110` | Handle revocation | `shm_revoke()` (when available) |
| `src/aip_qplms.c:55-70` | Crash recovery | `qplms_register()` / `qplms_heartbeat()` via `dlopen` |
| `src/main.c:30-35` | Async-signal-safe shutdown | `_exit(0)` in signal handler |

## Project Structure

```
score-aip-qnx/           (~1950 lines of C, 26 files)
├── include/
│   ├── scoreai.h          # Public client API (error codes, types, functions)
│   ├── aip_proto.h        # Wire protocol (8 devctl commands, message structs)
│   ├── aip_resmgr.h       # Service context struct
│   ├── aip_model.h        # Model manager + backend interface
│   ├── aip_secpol.h       # Security policy checker
│   ├── aip_shm.h          # Sealed shared memory interface
│   └── aip_qplms.h        # QPLMS lifecycle management
├── src/
│   ├── main.c             # Resource manager, devctl, unblock handler, thread pool
│   ├── aip_model.c        # Model lifecycle with per-PID ownership
│   ├── aip_secpol.c       # secpol integration (dlopen)
│   ├── aip_shm.c          # Sealed shared memory (QNX + POSIX fallback)
│   └── aip_qplms.c        # QPLMS integration (dlopen)
├── backend/
│   └── backend_stub.c     # Stub backend (configurable delay, cancel support)
├── client/
│   └── scoreai.c          # Client library (libscoreai.a)
├── demo/
│   ├── demo_deadline.c    # Deadline enforcement (pass/cancel/no-deadline)
│   ├── demo_secpol.c      # Security policy demo
│   ├── demo_priority.c    # Priority inheritance with two threads
│   ├── demo_fuzz.c        # Red-team fuzz regression (2000 random + ownership)
│   └── demo_shm.c         # Sealed SHM lifecycle demo
├── scripts/
│   ├── qemu_test.sh       # Automated QEMU test runner
│   └── run_qemu.sh        # Manual QEMU boot script
├── docs/
│   └── ARCHITECTURE.md    # Architecture overview
├── Makefile               # Cross-compile with qcc (x86_64 / aarch64le)
├── LICENSE                # Apache-2.0
└── README.md
```

## Hackathon Category

**Open-Source Contribution & Ports** — This is a new repository implementing an unimplemented Eclipse S-CORE feature request on QNX 8.0.

Also competing for: **Best use of QNX-specific Technologies** ($3,500)

## Target & Toolchain

- **QNX Version:** QNX SDP 8.0 (QNX OS 8.0)
- **Target:** x86_64 (QEMU), aarch64le (cross-compiled)
- **Toolchain:** qcc -Vgcc_ntox86_64 / -Vgcc_ntoaarch64le
- **Host:** Ubuntu 22.04/24.04

## License

Apache-2.0 — matching [Eclipse S-CORE's license](https://github.com/eclipse-score/score/blob/main/LICENSE).

## Authors

- Dhairya Patel ([@DhairyaPatel-Devloper](https://github.com/DhairyaPatel-Devloper))
- Harsh ([@harshbhx](https://github.com/harshbhx))
