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
| Entry point | `src/main.c` | CLI args, thread pool, signal handling |
| Resource manager | `src/main.c` | devctl dispatch, unblock and close handling |
| Buffers | `src/aip_buf.c` | Maps client buffers passed as shared memory handles |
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
    int   (*invoke)(..., aip_job_t *job, ...);  /* polls aip_job_should_stop() */
    int   (*cancel)(...);                       /* optional */
} aip_backend_ops_t;
```

The stub backend simulates inference with `nanosleep()`, checking every
10 ms whether the job was cancelled or passed its deadline.

## Security Model

The service asks `secpol_check_permission()` about every request, using the
sender's `_msg_info` as filled in by the kernel. Loading and unloading need
`scoreai/load`; invoke, cancel and status need `scoreai/invoke`. On top of
that, a process can only use, cancel or unload models it loaded itself.

Without a security policy, `libsecpol` grants these permissions to root only
(or to the group in the service's `SECPOL_scoreai_GID` variable). With `-s`
the service refuses to start unless a policy defines them.

Example policy fragment (not yet exercised on a policy-enabled image; the
service has to run with type `score_aip_t`):

```
type score_aip_t;
type perception_t;

class scoreai { load invoke };

allow perception_t score_aip_t:scoreai {
    load invoke
};
```
