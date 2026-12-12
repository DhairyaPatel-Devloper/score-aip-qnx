# Architecture

## Overview

score-aip-qnx is a QNX 8.0 resource manager that implements the
Eclipse S-CORE AI Platform spec. It runs as a standalone process
at `/dev/score/aip` and serves multiple client processes via a
thread pool with priority inheritance.

## Design Principles

1. **Every spec requirement maps to a QNX kernel primitive.**
   No user-space reimplementation of what the kernel already provides.

2. **The service is a process, not a library.**
   Crash isolation: if the inference backend crashes, the service
   restarts (via QPLMS) without affecting clients.

3. **Zero trust in callers.**
   The caller's identity comes from `_msg_info`, which the kernel
   fills. Access is checked via `secpol_check_permission()` and
   per-process model ownership (`_msg_info.pid`).

4. **Deadline enforcement is cooperative.**
   The client arms `TimerTimeout`, the kernel sends an unblock pulse,
   and the server cancels the backend job — all within milliseconds.

## Request Flow

```
Client                    Kernel              Server (worker 1)    Server (worker 2)
  │                         │                       │                     │
  │ TimerTimeout(200ms)     │                       │                     │
  │ devctl(INVOKE) ────────►│                       │                     │
  │                         │ MsgSend ─────────────►│                     │
  │                         │                       │ secpol_check()      │
  │                         │                       │ lock, slot.busy=1   │
  │                         │                       │ invoke(backend)     │
  │                         │                       │   ...sleeping...    │
  │                         │                       │                     │
  │          200ms fires    │                       │                     │
  │                         │ unblock pulse ────────┼────────────────────►│
  │                         │                       │                     │ cancel_by_rcvid()
  │                         │                       │                     │ backend.cancel()
  │                         │                       │                     │ return NOREPLY
  │                         │                       │ cancelled=1         │
  │                         │                       │ return ETIMEOUT     │
  │                         │ MsgReply ◄────────────│                     │
  │ devctl returns ◄────────│                       │                     │
  │ (ETIMEOUT, ~208ms)      │                       │                     │
```

## Component Map

| Component | File | Responsibility |
|---|---|---|
| Entry point | `src/main.c` | CLI args, thread pool, devctl dispatch, unblock handler |
| Model manager | `src/aip_model.c` | Load/unload/invoke with per-PID ownership, cancel by rcvid |
| Security | `src/aip_secpol.c` | secpol integration via dlopen (optional, fail-open/closed) |
| Sealed SHM | `src/aip_shm.c` | Zero-copy buffers with mprotect seal and handle revocation |
| QPLMS | `src/aip_qplms.c` | Crash recovery registration via dlopen (optional) |
| Stub backend | `backend/backend_stub.c` | Configurable-delay mock, 10 ms cancel polling |
| Client library | `client/scoreai.c` | devctl wrappers, TimerTimeout arming, deadline helpers |
| API header | `include/scoreai.h` | Public interface (error codes, types, functions) |
| Wire protocol | `include/aip_proto.h` | 8 devctl commands and message structs |

## Thread Pool

```
thread_pool_attr_t:
  lo_water  = 2    (minimum idle threads)
  hi_water  = 4    (grow up to this)
  increment = 1    (add one at a time)
  maximum   = 8    (hard cap)
```

While one worker is blocked inside a slow inference, another worker
handles the unblock pulse or new client requests. Priority inheritance
applies per worker thread (QNX default on message receive).

## Backend Plugin Interface

Backends implement `aip_backend_ops_t` (see `include/aip_model.h`):

```c
typedef struct aip_backend_ops {
    const char *name;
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

The stub backend simulates inference with `nanosleep()` in 10 ms chunks,
checking a `volatile int cancelled` flag each iteration. The delay is
configurable via the path ("stub:500" = 500 ms) and clamped to 0-10000 ms.

## Security Model

### Layer 1: secpol (type-based access control)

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
    # no scoreai permissions → EACCES
  }
```

Uses `secpol_check_permission(type_id, "scoreai", "invoke")` where
`type_id` is from `_msg_info` (unforgeable by the kernel). Loaded via
`dlopen("libsecpol.so")`. Fail-open by default; `-s` for fail-closed.

### Layer 2: Per-process ownership

- `_msg_info.pid` recorded at model load
- Unload/invoke/cancel check `owner_pid == caller_pid`
- Cross-process access returns `EPERM`

### Layer 3: Input validation

- `msg->i.nbytes` validated against expected struct size → EINVAL
- Empty name/path rejected
- Stub delay clamped 0-10000 ms

## Sealed Shared Memory

Zero-copy data transfer between client and service:

| Step | API | Purpose |
|------|-----|---------|
| Allocate | `shm_open` + `ftruncate` + `mmap` | Create buffer |
| Write | `memcpy(buf.ptr, data, size)` | Fill with input data |
| Seal | `mprotect(ptr, size, PROT_READ)` | Prevent producer tampering |
| Transfer | Pass `handle` via devctl `input_shm` | Zero-copy to service |
| Revoke | `shm_revoke(handle)` | Invalidate after use |
| Free | `munmap` + `close` | Release resources |

QNX 8.0 extensions (`shm_create_handle`, `SHMCTL_SEAL`, `shm_revoke`) are
used when available; falls back to POSIX shm + mprotect for QEMU/dev.

## Threat Model

| Attack Vector | Defence | Verified |
|--------------|---------|----------|
| Truncated devctl payload | nbytes validation → EINVAL | ✅ demo_fuzz |
| Random garbage payloads | Service survives 2000 random requests | ✅ demo_fuzz |
| Cross-process model theft | owner_pid check → EPERM | ✅ demo_fuzz |
| Priority inversion | Thread pool + QNX priority inheritance | ✅ demo_priority |
| Deadline evasion by slow backend | 10 ms cancel check loop | ✅ demo_deadline |
| Resource exhaustion (delay) | Stub delay clamped 0-10000 ms | ✅ Code review |
| No secpol in production | -s flag for fail-closed | ✅ Code review |
| Sealed buffer tampering | mprotect(PROT_READ) after write | ✅ demo_shm |
