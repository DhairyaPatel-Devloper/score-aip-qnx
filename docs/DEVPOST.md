# Devpost Submission Text

## Project Name
score-aip-qnx

## Short Description
First implementation of Eclipse S-CORE's AI Platform specification on QNX 8.0 — a resource manager that provides deadline-bound inference with priority inheritance, sealed shared memory, and kernel-enforced access control.

## What it does

score-aip-qnx is a QNX 8.0 resource manager at `/dev/score/aip` that lets any process load AI models, run inference with hard deadlines, and get results — or a clean cancellation — within the time budget.

**The key demo:** a 2000 ms model is given a 200 ms deadline. The service cancels the job and replies with ETIMEOUT in ~208 ms. Without deadline enforcement, the client would wait the full 2000 ms.

The service handles multiple clients simultaneously via a thread pool, enforces per-process model ownership, checks security policy, and uses sealed shared memory for zero-copy data transfer. If it crashes, QPLMS restarts it automatically.

## Inspiration

Eclipse S-CORE (Mercedes-Benz, BMW, Bosch) published a draft AI Platform spec for safe ML inference on vehicles. QNX is "Priority 1" target. The spec page marks every technical detail as an open issue — no code exists. We built the first working implementation.

## How we built it

Pure C on QNX 8.0 — ~1950 lines, 26 files. Every spec requirement maps to a QNX kernel primitive:

- **Deadline enforcement:** `TimerTimeout()` + `_NTO_CHF_UNBLOCK` + a custom unblock handler that cancels the backend job by `rcvid`
- **Concurrency:** `thread_pool_create()` with 2–8 workers and automatic priority inheritance
- **Security:** `secpol_check_permission()` using unforgeable `_msg_info.type_id`, plus per-PID model ownership
- **Zero-copy:** `shm_open()` → `mprotect(PROT_READ)` seal → `shm_revoke()` invalidation
- **Crash recovery:** QPLMS registration via `dlopen("libqplms.so")`
- **Wire protocol:** 8 `devctl` commands (LOAD, UNLOAD, INVOKE, CANCEL, STATUS, BUF_ALLOC, BUF_FREE, INVOKE_ASYNC)

Tested on QNX 8.0 in QEMU (x86_64) with an automated test runner. Cross-compiles for aarch64le.

## Challenges we ran into

1. **Single-threaded resmgr can't cancel:** With one thread, the unblock pulse arrives but can't be processed until the invoke finishes — defeating the deadline. Solution: thread pool.
2. **memset clobbers devctl reply data:** `msg->o` and the data area overlap in QNX's devctl layout. We learned this the hard way when ownership checks silently returned success.
3. **SIGSEGV on startup:** A custom OCB allocator crashed on first connect. Fixed by using the standard flat resmgr pattern.
4. **No KVM in cloud QEMU:** Boot takes 85 seconds without hardware acceleration. We built an automated FAT-image test runner to make this bearable.

## Accomplishments we're proud of

- **208 ms cancellation** of a 2000 ms model — real cooperative cancel via kernel unblock pulses
- **Red-team hardened:** 2000 random devctl payloads, cross-process ownership attacks, all pass
- **Clean architecture:** pluggable backends, 3-layer security, sealed memory, crash recovery — in under 2000 lines
- **First S-CORE AI Platform implementation anywhere** — the spec has zero existing code

## What we learned

- QNX's `_NTO_CHF_UNBLOCK` mechanism is powerful but subtle — the client stays reply-blocked until the server explicitly replies
- `_msg_info` provides unforgeable caller identity that simplifies security
- Thread pools are essential for any resmgr that does blocking work
- The devctl message layout (input/output overlay) requires careful handling

## What's next

- **ONNX Runtime backend** — real ML inference instead of the stub
- **GPU shared memory** — leverage QNX typed memory for GPU buffers
- **Upstream PR** to Eclipse S-CORE with the spec implementation
- **Async invoke** — non-blocking inference with completion notification

## Built with

C, QNX SDP 8.0, QEMU, Make, qcc (GCC for QNX)

## Category

Open-Source Contribution & Ports
