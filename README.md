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
| Deadline-bound `Invoke()` | `TimerTimeout()` + `_NTO_CHF_UNBLOCK` pulse |
| Zero-copy buffers | `shm_create_handle()` / `SHMCTL_SEAL` |
| Caller identity verification | `_msg_info` → `type_id` from kernel |
| Access control | `secpol_check_permission()` with a custom `scoreai` class; root only when no policy is loaded |
| Crash isolation | Separate process (restart supervision not yet integrated) |

## Architecture

```
┌──────────────┐    ┌──────────────┐
│ perception   │    │ llm-planner  │    ← Client processes
│ (deadline:   │    │ (deadline:   │      (each at its own priority)
│  50ms)       │    │  2000ms)     │
└──────┬───────┘    └──────┬───────┘
       │  MsgSend()        │  MsgSend()
       │  (priority        │  (priority
       │   inherited)      │   inherited)
       ▼                   ▼
┌─────────────────────────────────────┐
│         /dev/score/aip              │  ← Resource manager
│                                     │
│  ┌─────────┐  ┌──────────────────┐  │
│  │ secpol  │  │  Model Manager   │  │
│  │ check   │  │                  │  │
│  │ type_id │  │  ┌────────────┐  │  │
│  └────┬────┘  │  │ Backend    │  │  │
│       │       │  │ (stub/ORT) │  │  │
│       ▼       │  └────────────┘  │  │
│  ┌─────────┐  │                  │  │
│  │deadline │  │  TimerTimeout    │  │
│  │enforce  │◄─│  _NTO_CHF_UNBLOCK│  │
│  └─────────┘  └──────────────────┘  │
└─────────────────────────────────────┘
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
# 1. Build a QNX image with score-aip included
mkqnximage --type=qemu --arch=x86_64 --build

# 2. Copy binaries to the image
#    (see scripts/run_qemu.sh for the full command)

# 3. Start the service
score-aip -b stub -v

# 4. Run the demo (in another terminal on the guest)
demo_deadline
```

### Expected Demo Output

```
=== score-aip-qnx: Deadline Enforcement Demo ===

Loaded perception     -> model_id=1 (success)
Loaded llm-planner    -> model_id=2 (success)

--- Test 1: Both models, 200ms deadline ---
  Perception (50ms) should PASS.
  LLM (2000ms) should be CANCELLED at deadline.

  perception:   status=success             latency=  50123 us  output=47 bytes
  llm-planner:  status=deadline expired    latency= 200045 us  output=0 bytes

--- Test 2: Same models, NO deadline ---
  Both should complete (LLM takes ~2s).

  perception:   status=success             latency=  50089 us  output=47 bytes
  llm-planner:  status=success             latency=2000112 us  output=47 bytes

=== Demo complete ===
```

## QNX-Specific Files and Functions

For hackathon judges — here's where QNX features are used:

| File | QNX Feature | Line |
|---|---|---|
| `src/main.c` | `dispatch_create()`, `resmgr_attach()` with `_NTO_CHF_UNBLOCK` | 89–98 |
| `src/aip_resmgr.c` | `_msg_info` for caller identity, `iofunc_devctl_default()` | 86–90 |
| `src/aip_resmgr.c` | Deadline check via `clock_gettime(CLOCK_MONOTONIC)` | 123–130 |
| `src/aip_secpol.c` | `secpol_check_permission()` via dlopen | 42–55 |
| `client/scoreai.c` | `TimerTimeout()` with `_NTO_TIMEOUT_SEND`, `SIGEV_UNBLOCK_INIT` | 95–104 |
| `include/scoreai.h` | `scoreai_clock_ns()` → `CLOCK_MONOTONIC` | 97 |

## Project Structure

```
score-aip-qnx/
├── include/
│   ├── scoreai.h          # Public client API
│   ├── aip_proto.h        # Wire protocol (devctl messages)
│   ├── aip_resmgr.h       # Resource manager internals
│   ├── aip_model.h        # Model manager + backend interface
│   └── aip_secpol.h       # Security policy checker
├── src/
│   ├── main.c             # Entry point, dispatch loop
│   ├── aip_resmgr.c       # devctl handlers (load/invoke/cancel)
│   ├── aip_model.c        # Model lifecycle management
│   └── aip_secpol.c       # secpol integration
├── backend/
│   └── backend_stub.c     # Mock backend (configurable delay)
├── client/
│   └── scoreai.c          # Client library (libscoreai.a)
├── demo/
│   ├── demo_deadline.c    # Deadline enforcement demo
│   └── demo_secpol.c      # Security policy demo
├── Makefile               # Cross-compile with qcc
└── README.md
```

## Hackathon Category

**Open-Source Contribution & Ports** — This is a new repository implementing an unimplemented Eclipse S-CORE feature request on QNX 8.0.

Also competing for: **Best use of QNX-specific Technologies**

## Target & Toolchain

- **QNX Version:** QNX SDP 8.0 (QNX OS 8.0)
- **Target:** x86_64 (QEMU), aarch64le
- **Toolchain:** qcc (GCC variant for QNX)
- **Host:** Ubuntu 22.04/24.04

## License

Apache-2.0 — matching [Eclipse S-CORE's license](https://github.com/eclipse-score/score/blob/main/LICENSE).

## Authors

- Dhairya Patel ([@DhairyaPatel-Devloper](https://github.com/DhairyaPatel-Devloper))
- Harsh ([@harshbhx](https://github.com/harshbhx))
