# score-aip-qnx

**First implementation of [Eclipse S-CORE's AI Platform](https://eclipse-score.github.io/score/main/features/ai_platform/) on QNX 8.0**

> Deadline-bound inference with priority inheritance, sealed shared memory, and kernel-enforced access control.

[![License](https://img.shields.io/badge/license-Apache--2.0-blue.svg)](LICENSE)
[![QNX](https://img.shields.io/badge/QNX-8.0-green.svg)](https://www.qnx.com/)
[![S-CORE](https://img.shields.io/badge/Eclipse-S--CORE-orange.svg)](https://eclipse-score.github.io/score/)

## What is this?

The Eclipse S-CORE project (Mercedes-Benz, BMW, Bosch, and others) defines an **AI Platform** feature for safe, deadline-aware ML inference on vehicles. The spec is written but [no implementation exists](https://eclipse-score.github.io/score/main/features/ai_platform/). QNX is listed as "Priority 1" target.

This project is the **first working implementation**, built as a QNX 8.0 resource manager that maps the core requirements to QNX kernel primitives:

| S-CORE Spec Requirement | QNX 8.0 Primitive |
|---|---|
| Priority-aware scheduling | Priority inheritance on `MsgReceive()` (default) |
| Deadline-bound `Invoke()` | `TimerTimeout()` + `_NTO_CHF_UNBLOCK` pulse, also checked in the service |
| Concurrent multi-client | `thread_pool_create()` (2–8 workers) |
| Zero-copy buffers | `shm_create_handle()` / `shm_open_handle_pid()` on `SHMCTL_SEAL`ed objects |
| Caller identity verification | `_msg_info`, filled in by the kernel |
| Access control | `secpol_check_permission()` with a custom `scoreai` class; root only when no policy is loaded |
| Crash isolation | Separate process (restart supervision not yet integrated) |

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
│  │            │  per-PID owner) │   │
│  ├────────────┴─────────────────┤   │
│  │  Backend (pluggable)         │   │
│  │  stub (configurable delay)   │   │
│  │  ONNX Runtime (future)       │   │
│  └──────────────────────────────┘   │
│  Zero-copy buffers │ Atomic stats   │
└─────────────────────────────────────┘
```

## Demo Output

Output captured from an earlier version has been removed because it no longer
matches the code. It will be re-captured from QNX 8.0 in QEMU.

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

### Test

```bash
# Portable core (model manager + stub backend), no QNX SDP needed
make test-host

# On QNX 8.0 in QEMU: build the image once, then run every demo
mkqnximage --type=qemu --arch=x86_64 --build      # in $IMAGE_DIR/..
make && IMAGE_DIR=/path/to/output scripts/qemu_test.sh
```

`qemu_test.sh` exits non-zero if any demo fails or does not finish.

| Demo | What it checks |
|---|---|
| `demo_deadline` | a 50 ms model meets a 200 ms deadline, a 2 s model is cancelled |
| `demo_priority` | an urgent request completes while a slow inference is running |
| `demo_fuzz` | malformed requests, cross-process access, cleanup of dead clients |
| `demo_shm` | zero-copy data path, sealing, stolen and forged handles |
| `demo_secpol` | root is allowed, an unprivileged user is refused |

The stub backend stands in for a real inference engine: it waits for the
configured time and returns a fixed result plus the size and byte sum of the
input, to show the data arrived. An ONNX Runtime backend is planned (#9).

## Limitations

- Sealing fixes a buffer's size, not its contents: a client can still modify
  its input while inference is running.
- One inference per model at a time, six in total.
- Automatic restart by a process monitor is not integrated.

## QNX-Specific Files and Functions

| File | Function | QNX feature |
|---|---|---|
| `src/main.c` | `main()` | `resmgr_attach()`, `thread_pool_create()`, priority inheritance through message passing |
| `src/main.c` | `aip_devctl()` | `_msg_info` caller identity, `iofunc_attr_unlock()` around inference |
| `src/main.c` | `aip_unblock()`, `unblock_pending()` | `_NTO_CHF_UNBLOCK`, `_NTO_MI_UNBLOCK_REQ` |
| `src/main.c` | `aip_close_ocb()` | releases a dead client's models |
| `src/aip_secpol.c` | `aip_secpol_check()` | `secpol_check_permission()` |
| `src/aip_buf.c` | `aip_buf_map()` | `shm_open_handle_pid()`, `SHMCTL_GET_FLAGS` |
| `client/scoreai.c` | `scoreai_buf_alloc()` | `SHM_ANON`, `shm_ctl(SHMCTL_ANON \| SHMCTL_SEAL)` |
| `client/scoreai.c` | `scoreai_invoke()` | `shm_create_handle()`, `TimerTimeout()`, `ConnectServerInfo()` |

## Project Structure

```
score-aip-qnx/
├── include/
│   ├── scoreai.h          # Public client API (error codes, types, functions)
│   ├── aip_proto.h        # Wire protocol (devctl commands, message structs)
│   ├── aip_resmgr.h       # Service context struct
│   ├── aip_model.h        # Model manager + backend interface
│   ├── aip_secpol.h       # Security policy checker
│   └── aip_buf.h          # Service side of the zero-copy buffers
├── src/
│   ├── main.c             # Resource manager, devctl, unblock handler, thread pool
│   ├── aip_model.c        # Model lifecycle with per-PID ownership
│   ├── aip_secpol.c       # Permission checks (libsecpol)
│   └── aip_buf.c          # Maps client buffers from shared memory handles
├── backend/
│   └── backend_stub.c     # Stub backend (configurable delay, cancel support)
├── client/
│   └── scoreai.c          # Client library (libscoreai.a)
├── demo/
│   ├── demo_deadline.c    # Deadline enforcement (pass/cancel/no-deadline)
│   ├── demo_secpol.c      # Security policy demo
│   ├── demo_priority.c    # Priority inheritance with two threads
│   ├── demo_fuzz.c        # Red-team fuzz regression (2000 random + ownership)
│   └── demo_shm.c         # Zero-copy data path and handle attacks
├── tests/host/            # Tests for the portable core (make test-host)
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
