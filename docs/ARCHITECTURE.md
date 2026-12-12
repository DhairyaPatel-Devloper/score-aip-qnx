# Architecture

## Overview

score-aip-qnx is a QNX 8.0 resource manager that implements the
Eclipse S-CORE AI Platform spec. It runs as a standalone process
at `/dev/score/aip` and serves multiple client processes.

## Design Principles

1. **Every spec requirement maps to a QNX kernel primitive.**
   No user-space reimplementation of what the kernel already provides.

2. **The service is a process, not a library.**
   Crash isolation: a backend crash takes down only the service, not
   its clients. Automatic restart by a process monitor is not yet
   integrated.

3. **Zero trust in callers.**
   The caller's identity comes from `_msg_info`, which the kernel
   fills. Access is checked via `secpol_check_permission()`.

## Request Flow

```
Client                    Kernel                   score-aip
  │                         │                         │
  ├─ MsgSend(devctl) ──────►│                         │
  │                         ├─ schedule at caller's ──►│
  │                         │  priority (inheritance)  │
  │                         │                         ├─ secpol_check(_msg_info)
  │                         │                         │  DENIED? → reply EACCES
  │                         │                         │
  │                         │                         ├─ decode devctl cmd
  │                         │                         │
  │  [if deadline set]      │                         │
  ├─ TimerTimeout() ───────►│                         │
  │                         │  [timeout fires]        │
  │                         ├─ _PULSE_CODE_UNBLOCK ──►│
  │                         │                         ├─ cancel backend job
  │                         │                         ├─ reply ETIMEOUT
  │                         │                         │
  │  [normal completion]    │                         │
  │                         │◄── MsgReply(result) ────┤
  │◄────────────────────────┤                         │
```

## Component Map

| Component | File | Responsibility |
|---|---|---|
| Entry point | `src/main.c` | CLI args, dispatch loop, signal handling |
| Resource manager | `src/aip_resmgr.c` | devctl dispatch, OCB management, deadline check |
| Model manager | `src/aip_model.c` | Load/unload/invoke with locking, backend dispatch |
| Security | `src/aip_secpol.c` | secpol integration via dlopen (optional) |
| Stub backend | `backend/backend_stub.c` | Configurable-delay mock for testing |
| Client library | `client/scoreai.c` | devctl wrappers, TimerTimeout arming |
| API header | `include/scoreai.h` | Public interface |
| Wire protocol | `include/aip_proto.h` | devctl command codes and message structs |

## Backend Plugin Interface

Backends implement `aip_backend_ops_t` (see `include/aip_model.h`):

```c
typedef struct aip_backend_ops {
    const char *name;
    int   (*init)(void **priv);
    void  (*fini)(void *priv);
    int   (*load)(...);
    void  (*unload)(...);
    int   (*invoke)(...);
    int   (*cancel)(...);
} aip_backend_ops_t;
```

The stub backend simulates inference with `nanosleep()` and supports
cancel via a volatile flag checked every 10ms.

## Security Model

```
secpol.conf:
  class scoreai {
    permission invoke;
    permission load;
  }

  type perception_t {
    allow scoreai invoke;
    allow scoreai load;
  }

  type untrusted_t {
    # no scoreai permissions
  }
```

The service calls `secpol_check_permission(type_id, "scoreai", "invoke")`
using the caller's `type_id` from `_msg_info`. When no security policy
is configured (development/QEMU), all callers are allowed.
