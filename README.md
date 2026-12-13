# score-aip: the S-CORE AI Platform on QNX OS 8.0

A car's computer has to run AI with very different stakes side by side. The
model that decides whether to brake must answer within milliseconds, every
time. The LLM co-pilot that explains the road can wait, but it should not
steal the CPU from anything that matters. Both models must be the ones the
manufacturer signed, and a bad update must be reversible.

**score-aip** is one service that does this on QNX OS 8.0. It implements the
model execution and model lifecycle parts of the
[Eclipse S-CORE AI Platform](https://eclipse-score.github.io/score/main/features/ai_platform/)
feature request, which lists QNX as a priority-1 target, and it is built on
QNX message passing:

- **Safety models answer at the caller's priority, inside a hard deadline.**
  The resource manager thread that receives a safety request runs it at the
  sending thread's priority. The client's `TimerTimeout()` deadline reaches
  the service as a kernel unblock pulse, so a late request is stopped and
  still gets a clean reply.
- **Best-effort models get a CPU budget, not the whole CPU.** The LLM runs on
  `SCHED_SPORADIC` workers: a budget per period at one priority, then
  background priority. Replies are deferred (`MsgReplyv()`), so a long
  generation never holds a service thread. With a deadline, the caller gets
  the tokens produced so far.
- **Every model is a signed, versioned package.** Ed25519 signature, per-file
  and aggregate SHA-256, an AI bill of materials, staged install, atomic
  activation, approved last-known-good, rollback with a signed floor. This
  follows the S-CORE model package draft
  ([ai_platform PR #19](https://github.com/eclipse-score/ai_platform/pull/19)).
- **Least privilege per operation.** `load`, `invoke`, `lifecycle` and `admin`
  are permissions of a custom secpol class, checked against the kernel's
  `_msg_info` for every message.

Category: **Automotive & Mobility**. Team: Dhairya Patel, Harsh Bhanushali.

![Live drive dashboard: the 64-beam scan the perception model sees, the brake decision, latency against the 10 ms deadline, the planner's advice and every lifecycle decision](docs/img/dashboard-linux-brake.png)

*The live dashboard, here from the Linux development build. On QNX it is
served by the target itself (`scripts/qnx_run.sh live`).*

## The demo in 40 seconds

`demo_drive` drives a simulated car at 50 Hz on one score-aip service:

| Time | What happens | What the platform does |
|---|---|---|
| always | Every 20 ms the forward range scan goes to the perception model | Safety domain: served inline at priority 30, 10 ms deadline; the class drives the brakes |
| every 1 s | The LLM planner writes advice for the current scene | QM domain: sporadic workers, 400 ms deadline, partial results allowed |
| always | Two assistant clients hammer the same planner | Their load stays in the QM budget |
| 8 s | A forged `planner 1.0.0` with different bytes is pushed | Refused at register: `IDENTITY_CONFLICT` |
| 11 s | A package whose model was edited after signing | Refused at verify: `HASH_MISMATCH` |
| 14 s | A package signed by an unknown key | Refused at verify: `SIGNATURE_INVALID` |
| 17 s | Signed planner 1.1.0 is installed | Verified, activated; clients reload |
| 27 s | Its health check fails (injected) | Rolled back to the approved last-known-good 1.0.0 |
| 33 s | The sensor is blinded for 1.5 s | Perception says `SENSOR_FAULT`; minimal-risk stop |

On the Linux development build (2 vCPU) every run so far had **0 deadline
misses and 0 collisions**, but the latency tail moves from run to run: p99
between 0.08 and 3.8 ms, worst cases up to 7.8 ms against the 10 ms deadline.
That is the problem QNX solves: a Linux socket cannot pass the client's
priority to the service thread, so it competes with the LLM workers. QNX
results come from `scripts/qnx_run.sh test` into [`results/`](results/) and
[docs/RESULTS.md](docs/RESULTS.md).

## Quick start

### Linux (any x86-64 machine, about two minutes)

```sh
make && make test                   # build, 297 unit checks, end-to-end suite
scripts/linux_demo.sh               # the drive scenario in the terminal
scripts/linux_demo.sh web           # the same, dashboard at http://localhost:8080
```

### QNX OS 8.0 in QEMU

```sh
source ~/qnx800/qnxsdp-env.sh
mkqnximage --type=qemu --arch=x86_64 --build      # once, in /tmp/qimg
scripts/qnx_run.sh all     # build with qcc, boot QNX, run every demo, collect results/qnx-<date>/
scripts/qnx_run.sh live    # boot QNX with the dashboard served to http://localhost:8080
```

[docs/RUNBOOK_QNX.md](docs/RUNBOOK_QNX.md) has every step and the expected
output. [docs/CODELAB.md](docs/CODELAB.md) walks through building your own
safety and QM models on score-aip in about 45 minutes.

## Where QNX does the work

| Need | QNX mechanism | Code |
|---|---|---|
| Serve a safety request at its client's priority | Message-driven priority inheritance in the resmgr thread pool, shown by reading `sched_curpriority` while serving (`PRIO`/`FROM` in `cat /dev/score/status`, checked by `demo_priority`) | `os/qnx/aip_server_qnx.c`: `main()` (`thread_pool_create`), `do_invoke()`; `aip_platform_cur_prio()` |
| Stop a late request and still reply | Client `TimerTimeout(SIGEV_UNBLOCK)`; server `io_unblock` with `MsgInfo()` / `_NTO_MI_UNBLOCK_REQ` | `os/qnx/scoreai_transport_qnx.c`: `aipc_call()`; server: `qnx_unblock()` |
| Long LLM jobs without holding a server thread | `_RESMGR_NOREPLY` and a later `MsgReplyv()` | `do_invoke()`, `qm_complete()` |
| Bound the LLM's CPU use | `SCHED_SPORADIC` workers (budget, period, low priority) | `os/qnx/aip_platform_qnx.c`: `aip_platform_start_qm_worker()` |
| Know what each model really costs | Per-thread CPU clock (`CLOCK_THREAD_CPUTIME_ID`) read around every runtime call; QNX 8.0 has no adaptive partitioning and points to sporadic scheduling plus per-thread runtime clocks instead | `core/aip_core.c`: `run_job()` |
| Clients must not serialise | Attribute lock released around inference | `qnx_devctl()` |
| Reclaim a client that dies | `close_ocb` callout | `qnx_close_ocb()` |
| Per-operation least privilege | `secpol_get_permission()`, `secpol_check_permission()` on `_msg_info` | `os/qnx/aip_access_qnx.c` |
| Large inputs without copies | `shm_open(SHM_ANON)`, `shm_create_handle()` for the service PID, `shm_open_handle()` | `aipc_buf_alloc()`, `aipc_buf_handoff()`, `map_handle()` |
| See it in the system profiler | `trace_logi()` user events next to kernel scheduling events | `aip_platform_trace()` |
| Inspect it from any shell | A second resmgr pathname: `cat /dev/score/status` renders live models, latency and packages | `status_read()`, `render_status()` |
| Log like a QNX service | slogger2 (`slog2_register`, `slog2f`); `slog2info -b score-aip` | `slog_init()` |

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains the design and the two
rules that keep deferred replies safe when QNX reuses a receive ID.

## S-CORE alignment

| S-CORE AI Platform requirement | Status |
|---|---|
| `workloads_execution`: run ML workloads | Native MLP and tiny-LLM runtimes on verified bytes |
| `static_backend`: backends chosen at build time | `make BACKENDS="stub mlp llm"` |
| `safety_backends`, `agent_execution`: criticality and budgets | Safety domain inline at client priority; QM domain on sporadic workers |
| `model_verification`, `model_lifecycle` | PR #19 lifecycle: register, verify, activate, rollback, load |
| `qnx_linux_support` | Same core and API on QNX (resmgr) and Linux (socket) |
| `observability` | Per-model p50/p99 and CPU time, `cat /dev/score/status`, `scoreai top`, slogger2, tracelogger events |
| `embedded_efficiency` | No allocation per request in the runtimes; small static models |

Details, tests per requirement and what is out of scope:
[docs/SPEC_MAPPING.md](docs/SPEC_MAPPING.md). Our review of the package draft,
with nine concrete findings, is in [docs/UPSTREAM.md](docs/UPSTREAM.md).

## What is real, and what is not

- The models are real, small and trained here: an MLP (16,964 parameters) on
  synthetic range scans, and a 450k-parameter character-level Llama on
  rule-generated scene descriptions. They show real compute with real
  deadlines; they are not a driving product.
- The QNX code is compile-checked on every commit against a stub sysroot
  written from the QNX 8.0 documentation (`make qnx-check`), and built with
  `qcc` and run in QEMU by the team. Results are committed under `results/`.
- The example security policy ([policy/](policy/)) has not been tested on a
  policy-enabled image yet. The QEMU runs use libsecpol's documented
  no-policy rules (`SECPOL_scoreai_<perm>_GID`, else root).
- On QNX a read-only shared-memory handle stops the service from writing a
  client's buffer, but not the client from changing it mid-read. That can
  only spoil the client's own result. See [SECURITY.md](SECURITY.md).

## Repository

```
include/      public API (scoreai.h) and wire protocol (aip_proto.h)
core/         OS-independent service core, package store, metrics, SHA-256
backends/     runtimes: stub, native MLP (AIPW), native tiny Llama (AIPL)
os/qnx/       resource manager, secpol access, sporadic workers, devctlv transport
os/linux/     development server and transport (UNIX socket)
client/       libscoreai
tools/        scoreai CLI, aipkg packaging and signing, training scripts
models/       model sources, signed packages, trust key, deployment config
demo/         demos, the drive scenario and its dashboard
tests/        unit, golden, schema and end-to-end tests, stub QNX sysroot
scripts/      QNX QEMU runs, Linux demo
results/      measured runs (Linux reference, QNX runs)
docs/         architecture, spec mapping, runbook, codelab, formats, results
```

## Documentation

[Architecture](docs/ARCHITECTURE.md) ·
[S-CORE mapping](docs/SPEC_MAPPING.md) ·
[QNX runbook](docs/RUNBOOK_QNX.md) ·
[Codelab](docs/CODELAB.md) ·
[Formats](docs/FORMATS.md) ·
[Results](docs/RESULTS.md) ·
[Security](SECURITY.md) ·
[Roadmap](docs/ROADMAP.md) ·
[PRD](docs/PRD.md) ·
[Upstream review](docs/UPSTREAM.md) ·
[Changelog](docs/CHANGELOG.md)

## Licences and credits

Apache-2.0. Vendored: jsmn (MIT), Monocypher (BSD-2-Clause or CC0), the
S-CORE model package schema (Apache-2.0). The tiny-Llama runtime follows
Andrej Karpathy's llama2.c (MIT). See [third_party/README.md](third_party/README.md).
