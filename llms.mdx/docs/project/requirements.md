# Requirements (/docs/project/requirements)

| | |
|---|---|
| Product | `score-aip-qnx`: an AI inference service for QNX OS 8.0, built on the Eclipse S-CORE AI Platform draft |
| Hackathon | QNX Global Hackathon 2026, category **Automotive & Mobility** (software-defined vehicle) |
| Owners | Dhairya Patel (repo owner), Harsh Bhanushali (contributor) |
| Status | v0.2 in progress, submission deadline 15 Dec 2026, 14:00 ET |
| Upstream specs | [S-CORE AI Platform feature request](https://eclipse-score.github.io/score/main/features/ai_platform/index.html), [AI Platform requirements](https://eclipse-score.github.io/score/main/features/ai_platform/requirements/index.html), [AI Model Package draft: eclipse-score/ai_platform#2](https://github.com/eclipse-score/ai_platform/issues/2) and [PR #19](https://github.com/eclipse-score/ai_platform/pull/19) |

## 1. Problem [#1-problem]

Carmakers are moving perception, driver monitoring and LLM copilots onto the same
central computer. On one ECU, a 50 ms emergency-braking classifier now shares the
CPU with a planner model that can take seconds to answer. Three things go wrong
when they share it naively:

1. **Head-of-line blocking.** The urgent request waits behind the slow one.
2. **No bounded answer time.** A model that runs long holds its caller hostage;
   the caller has no way to get *some* answer by its deadline.
3. **Untrusted models.** A model file is executable behaviour. Loading one
   that was swapped, corrupted or downgraded is a safety and security event.

Eclipse S-CORE, the open SDV middleware that runs on QNX, has an AI Platform
feature request for exactly this. It lists QNX as priority 1. Its requirements
cover signed model verification, build-time backend selection, model lifecycle
with rollback, resource budgets per criticality domain, and metrics. The
upstream `ai_platform` repository holds only template code today, and the
model-package draft (issue #2, PR #19) says it is "a contract, not an
implementation".

## 2. What we build [#2-what-we-build]

A QNX 8.0 **resource manager** at `/dev/score/aip` that:

- runs real models (a perception network and a small Llama-style planner), and
  can run ONNX models through an ONNX Runtime adapter;
- gives every request a **kernel-enforced deadline**: the client arms
  `TimerTimeout()`, the kernel sends the service an unblock pulse, and the
  service cancels the job. The planner returns the **text it produced so far**
  when its deadline hits (anytime inference);
- serves **safety work at the caller's priority** through QNX message-driven
  priority inheritance. QM work (the planner) goes to worker threads under a
  **`SCHED_SPORADIC` CPU budget**, so it cannot starve the safety domain, even
  when a high-priority client calls it;
- **implements the S-CORE AI Model Package draft**: register, verify, activate
  and rollback; Ed25519 detached signatures; SHA-256 per-file and aggregate
  hashes; atomic activation that survives a restart. `Load()` resolves only to
  the active, verified version;
- checks every operation against a **secpol custom permission class**
  (`scoreai { load invoke lifecycle admin }`), and falls back to QNX's
  documented group checks when no policy is loaded;
- takes large inputs through **single-use shared-memory handles** bound to
  the service's PID, so no buffer needs a public name;
- reclaims a client's sessions and queued jobs when it disconnects or dies;
- exposes metrics (p50/p99/max latency, deadline misses, cancellations, partial
  answers) through `scoreai top`, and writes tracelogger user events;
- builds the same core on **Linux** (S-CORE says every QNX feature must also run
  on Linux), which is how CI tests it.

## 3. Users [#3-users]

| Persona | Needs |
|---|---|
| Perception developer | A classifier answer within 10 ms, every time, whatever else runs |
| Copilot / planner developer | The best answer available by the deadline, not a timeout with nothing |
| OTA / integration engineer | Install, verify, activate and roll back model versions atomically, with signatures |
| Security engineer | Least privilege per operation; no model loads from arbitrary paths |
| Platform integrator | Budgets per criticality domain; metrics; same API on QNX and Linux |

## 4. Requirements, traced to S-CORE [#4-requirements-traced-to-s-core]

IDs in the first column are this project's. The S-CORE column gives the
upstream requirement each one derives from (`feat_req__ai_platform__*` from the
AI Platform requirements page, `comp_req__model_package__*` from
ai_platform PR #19).

| ID | Requirement | S-CORE trace | QNX mechanism | Target |
|---|---|---|---|---|
| R1 | Execute real ML models (classifier and a small language model) | `feat_req__ai_platform__workloads_execution` | Native C backends, no heap allocation per request | v0.2 |
| R2 | Optional ONNX Runtime backend for QM models | AI Platform backends section (ONNX Runtime for non-safety use) | `backends/backend_onnx.c`: ORT C API 14 opened with `dlopen()` before the lockdown, so any ONNX Runtime from 1.14 runs it; verified bytes in, never a path; one thread on the QM worker; `RunOptionsSetTerminate()` for cancel, deadline and client death; refused in the safety domain | 0.6.9 (the v0.2 entry here was wrong: its source never reached `backends/`). Tested against a stand-in library with the same C API (`tests/fake_ort.c`), and against ONNX Runtime 1.29.1 by `tests/ort_real.sh` (0.6.15; 10 of 10, `results/onnxruntime-20261214/`); QNX needs the qnx-ports ORT build |
| R3 | Mock adapter for testing without hardware | AI Platform backends section | `stub` backend | v0.1 (kept) |
| R4 | Backends chosen at build time | `feat_req__ai_platform__static_backend` | `make BACKENDS="stub mlp llm onnx"` (the default since 0.6.9); no runtime `-b` flag | v0.2 |
| R5 | Deadline-bound requests with clean cancellation | AI Platform safety section (bounded latency) | `TimerTimeout(SIGEV_UNBLOCK)` in the client, `_NTO_CHF_UNBLOCK` unblock pulse in the server, plus a server-side deadline check | v0.1 (cancel) → v0.2 (partial answers, queued-job cancel) |
| R6 | Budgets per criticality domain | `feat_req__ai_platform__agent_execution` | Safety domain at the client's priority; QM domain on `SCHED_SPORADIC` workers with deferred `MsgReplyv()` | v0.2 |
| R7 | Concurrent clients without head-of-line blocking | Safety section (freedom from interference) | Attribute lock released around inference; per-session state | v0.2 (fixes a v0.1 bug) |
| R8 | Package identity, staging, verification, activation, rollback | `feat_req__ai_platform__model_lifecycle`, `comp_req__model_package__{manifest,stage,activate,rollback}` | Store on the target filesystem; `rename()`-based atomic selection | v0.2 |
| R9 | Signed model verification before load | `feat_req__ai_platform__model_verification`, `comp_req__model_package__{verify,signature,load}` | Ed25519 (Monocypher), SHA-256 | v0.2 |
| R10 | Load resolves only the active verified version | `comp_req__model_package__load` | Load by package name and version constraint | v0.2 |
| R11 | Least-privilege access control per operation | AI Platform security section | `secpol_get_permission()` / `secpol_check_permission()` with a custom class | v0.2 (v0.1 called it with the wrong signature) |
| R12 | Secure buffer handoff for large inputs | Data pipeline investigation (shared memory) | `shm_open(SHM_ANON)`, `shm_create_handle()` for the server PID, `shm_open_handle()` | v0.2 (v0.1 code was not wired) |
| R13 | Reclaim resources of disconnected clients | Freedom from interference | `close_ocb` callout | v0.2 (v0.1 leaked slots) |
| R14 | Metrics: latency, memory, errors | `feat_req__ai_platform__observability` | Histograms, `scoreai top`, tracelogger user events, `cat /dev/score/status` (second resmgr pathname), slogger2 | v0.2 |
| R17 | CPU cost per request and per model | `feat_req__ai_platform__observability`, `feat_req__ai_platform__agent_execution` | Per-thread CPU clock (`CLOCK_THREAD_CPUTIME_ID`) around every runtime call; QNX 8.0 recommends it with sporadic scheduling in place of adaptive partitioning | v0.2 |
| R18 | Show which priority each request ran at inside the service | Safety section (freedom from interference) | `sched_curpriority` read in the serving thread; `PRIO`/`FROM` in the status file; `demo_priority` checks inheritance on QNX | v0.2 |
| R19 | Demonstrate the QM budget under contention | `feat_req__ai_platform__agent_execution` | `demo_budget`: the LLM's share with a priority-5 hog on every CPU should stay near the sporadic budget | v0.2 |
| R20 | Survive a crash of the service | Safety section (availability of the safety function) | Supervisor with `posix_spawnp()`; the kernel cleans up a dead resource manager at once; client reconnect with session replay; `SCOREAI_EUNAVAIL` lets the safety loop run its fail-safe | v0.3 |
| R21 | No priority inversion inside the service | Safety section (freedom from interference) | `PTHREAD_PRIO_INHERIT` on the core's locks (QNX default) | v0.3 |
| R22 | Event-driven clients: start a request, get its end as an event | `feat_req__ai_platform__agent_execution` | `scoreai_invoke_async()`: `MsgRegisterEvent()` secure event, `MsgDeliverEvent()` with the ticket in an updateable pulse; `_NTO_CHF_FIXED_PRIORITY` on the client's channel | v0.3 |
| R23 | Keep the LLM off the safety path's CPUs | Safety section (freedom from interference, spatial) | `-Q cpu=N`: `ThreadCtl(_NTO_TCTL_RUNMASK)` in each QM worker | v0.3 |
| R24 | Only trusted clients may open safety-domain models | Safety section (freedom from interference) | Custom ability `scoreai/safety` (`procmgr_ability_create()`), checked per safety load with `ConnectClientInfoAble()`; Linux: `SECPOL_scoreai_safety_GID`; `demo_safety_gate` | v0.3 |
| R25 | Least privilege for the service itself | AI Platform security section | One `procmgr_ability()` call denies and locks 30 abilities after start-up | v0.3 |
| R26 | Know what a crashed service was doing | `feat_req__ai_platform__observability` | Black box: lock-free ring in shared memory that outlives the process; post-mortem and "last crash" in status; `scoreai blackbox` | v0.3 |
| R27 | Clients and services from different releases must not misread each other | `feat_req__ai_platform__qnx_linux_support` (stable interfaces) | One version source; HELLO handshake with `SCOREAI_EVERSION`; SemVer releases with a release workflow | v0.3 |
| R28 | Show the timing claims from the kernel's clock, not only the service's | `feat_req__ai_platform__observability` | User events (request from client pid/tid, start, done, unblock) in the QNX kernel trace; `tools/kernel_trace.py` reports blocked time, preemptions, LLM CPU placement, CPU time by role | v0.4 |
| R29 | Find defects before reviewers do | `feat_req__ai_platform__qnx_linux_support` (quality) | Static analysis (gcc `-fanalyzer`, clang analyzer, cppcheck), long fuzzing under ASan and UBSan, a check that every QNX API the docs name is in the code; docs/AUDIT.md | v0.4 |
| R30 | A hung service must not hold its clients | `feat_req__ai_platform__safety_backends` (freedom from interference) | Heartbeat into supervisor-owned shared memory, gated on the core lock; kill and restart after 500 ms without a beat; black box says it hung | v0.4 |
| R31 | A model too slow for the target must not become active | `feat_req__ai_platform__model_lifecycle` | `budget_us` per model; activation measures the candidate on the target (p99) and refuses it with `BUDGET_EXCEEDED`; the active version stays; fails closed if it cannot measure | v0.5 |
| R32 | A safety client must learn at once that the service died | `feat_req__ai_platform__safety_backends` | QNX: `_NTO_CHF_COID_DISCONNECT` channel, `_PULSE_CODE_COIDDEATH` pulse matched with `scoreai_connection_fd()`; Linux: `POLLHUP`; `demo_death` | v0.5 |
| R33 | Every answer must say whether its input was inside what the model was trained on | `feat_req__ai_platform__model_lifecycle` (the package carries it), `feat_req__ai_platform__safety_backends` | `monitor/domain.aipm` signed in the package: trained bounds per input and a novelty network; checked on a private copy before the model runs; flags, novelty and detail in every reply; counters per model; `demo_odd` | v0.6 |
| R34 | A client or an integrator must be able to refuse out-of-domain answers | `feat_req__ai_platform__safety_backends` | `SCOREAI_F_IN_DOMAIN` per request, `monitor=enforce` per deployment rule: `SCOREAI_EDOMAIN`, the model does not run | v0.6 |
| R35 | The drive must not move on an out-of-domain CLEAR alone | system level (demo) | lane rule on the scan within 20 m, dashboard verdict, `check_drive.py --monitor` | v0.6 |
| R36 | The QNX run must fail early and say why | process | `scripts/qnx_run.sh doctor`; `ACCEL` recorded in `target.txt`; prototype check of the rarest calls against the 8.0 reference | v0.6 |
| R37 | A gap in a model's trained domain must be closable through the lifecycle | `feat_req__ai_platform__model_lifecycle` | perception 1.1.0 trained on the missing speeds, signed with its own monitor, verified, admitted, activated, rolled back in `demo_odd -P`; `compare_models.py` | v0.6.2 |
| R38 | A crash must be restarted as fast as the service starts, however soon after start-up it came | `feat_req__ai_platform__safety_backends` | the supervisor waits for SIGCHLD (no poll); a start-up failure is a service that never beat, and only that is held back or given up on; `tools/measure_restart.sh`, e2e | v0.6.3 |
| R39 | Only a crash may be reported as a crash | `feat_req__ai_platform__observability` | an orderly stop marks the black box clean (Linux and QNX); a long report is whole in the log and the post-mortem, whole words in status; e2e, `test_core` | v0.6.3 |
| R40 | The codelab must run exactly as written | process | `tools/check_codelab.py` runs every command block of `docs/CODELAB.md` in one shell and checks every output it shows, in CI; `scoreai wait` instead of sleeps | v0.6.3 |
| R41 | A service that hangs while it starts must not be waited for forever | `feat_req__ai_platform__safety_backends` | the supervisor kills a child with no first beat `SCOREAI_START_MS` after its spawn and counts it as a start-up failure; e2e (a service blocked on its `deploy.conf`) | v0.6.4 |
| R42 | A post-mortem must show whether the model was answering outside its training | `feat_req__ai_platform__observability` | black box domain events at each change of a session's verdict; `test_core`, e2e | v0.6.4 |
| R43 | A crash storm must not take a CPU from the rest of the system | `feat_req__ai_platform__safety_backends` (freedom from interference) | from the fifth restart within 10 s the supervisor waits 500 ms before each start; it never gives up on a service that starts; e2e, `results/linux-20261213/storm-0.6.6.txt` | v0.6.6 |
| R44 | Hostile input must never reach a model unchecked, nor crash the service | `feat_req__ai_platform__safety_backends` | `demo_fuzz` sends hostile inputs to perception through its domain monitor (100,000 under ASan + UBSan, 1,500 in CI); `test_core` fuzzes the monitor parser | v0.6.7 |
| R45 | A small target must be able to free space without losing its way back or a version's meaning | `feat_req__ai_platform__model_lifecycle`, upstream finding F6 | `remove` refuses the active version and the rollback target; a removed version keeps its hash, so it returns only with the same bytes; `rename()` first, finished at the next start if cut short | 0.6.10 |
| R46 | A hijacked service must not be able to bring code of its own | `feat_req__ai_platform__safety_backends` (freedom from interference), cybersecurity | `-X`: after start-up QNX denies and locks `prot_exec` and `prot_write_and_exec`, Linux installs a seccomp filter on every thread; the service exits if refused; `tests/test_nocode.c`, `nocode.txt` | 0.6.11 (opt-in until the QNX run) |
| R47 | A new model version must show how it answers on the vehicle's own inputs before it may replace the active one | `feat_req__ai_platform__model_lifecycle` (activation), ISO/PAS 8800 (output insufficiencies) | Shadow mode (0.6.18): `scoreai pkg shadow`, the copy taken after the active version answered, compared class by class on a QM worker; `shadow_frames=N` refuses activation before N compared frames; never delays a request, never holds back a rollback | Done in 0.6.18 |
| R15 | Portable core, same API on Linux | `feat_req__ai_platform__qnx_linux_support` | UNIX socket transport, `SO_PEERCRED`, sealed `memfd` | v0.2 |
| R16 | Efficient embedded runtime | `feat_req__ai_platform__embedded_efficiency` | Preallocated sessions, small models, measured footprint | v0.2 |

Out of scope, as in upstream: ASIL-B qualification, OTA backend, model store
service, GPU accelerators, model encryption.

## 5. Success metrics [#5-success-metrics]

Measured on QNX 8.0 in QEMU (x86_64) by the demos the QNX run executes
(`demo/demo_mixed.c` for latency under load, `demo/demo_drive.c` for the
drive, the others row by row) and recorded in `docs/RESULTS.md`. Absolute numbers on emulation are not hardware numbers; the
comparison between configurations is the result.

| Metric | Target |
|---|---|
| Perception p99 latency while the planner runs flat out, safety domain | ≤ 2× its idle p99 |
| Perception deadline misses over 1,000 periodic requests at 20 Hz with a 20 ms deadline | 0 |
| Same test with the v0.1 behaviour (serialised attribute lock) | Misses expected; recorded as the baseline |
| Planner cancellation latency after its deadline | ≤ one token's compute time |
| Tampered package (one byte changed in the model, the manifest or the signature) | Refused by verify, 100% of test cases |
| Rollback below `rollback.min_version` | Refused with `ROLLBACK_FORBIDDEN` |
| Client killed mid-request | Its sessions freed, the service keeps serving |
| Linux CI | Unit and end-to-end tests green under ASan, UBSan and TSan |
| Safety request priority inside the service (QNX) | Equal to the client's priority for every perception request in the drive run |
| LLM CPU share with a priority-5 hog on every CPU (QNX) | Within 0.5× to 1.6× of the sporadic budget (20% of a core), never starved |
| SIGKILL of the service during the drive | Perception answers again on the same session; no collision; gap frames run the fail-safe |

## 6. Milestones [#6-milestones]

| When (IST) | Milestone |
|---|---|
| 13 Dec | PRD, honest README, upstream review; core refactor with Linux CI; real backends; lifecycle |
| 14 Dec | QNX glue built and run on QEMU by Dhairya (runbook in `docs/RUNBOOK_QNX.md`); benchmark numbers in `docs/RESULTS.md` |
| 15 Dec | Video (under 3 min), Devpost text, submission before 15 Dec 14:00 ET (16 Dec 00:30 IST) |

## 7. Risks [#7-risks]

| Risk | Mitigation |
|---|---|
| QNX code cannot be compiled in the cloud workspace (no SDP licence there) | Core is portable and tested on Linux; QNX glue is compile-checked against stub headers that copy the QNX 8.0 signatures; runbook for a build on a licensed machine |
| `SCHED_SPORADIC` needs privileges or fails on the image | Service falls back to `SCHED_RR` at a low priority and says so at start-up |
| libsecpol missing on the image | `make SECPOL=0` builds without it and logs that access control is off |
| QEMU timing noise | Many runs, percentiles, and comparisons between configurations rather than absolute claims |
| Over-claiming | Every claim in README and Devpost points to a file and a test; status table marks what is verified on QNX and what is verified on Linux only |

## 8. Open questions [#8-open-questions]

- Should the planner run under an ONNX model instead of the native backend for the video? Native is deterministic and has no dependencies; ONNX shows ecosystem fit.
- ~~Post the upstream review (docs/UPSTREAM.md) on ai_platform PR #19 now, or after the hackathon?~~
  Posted on 13 Dec 2026, with fixes for F1, F7 and F9 in ai_platform#34.

---

*From [docs/PRD.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/PRD.md) in the repository.*