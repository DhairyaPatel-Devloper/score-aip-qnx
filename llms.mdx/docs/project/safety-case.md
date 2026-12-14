# Safety case (/docs/project/safety-case)

This page ties score-aip's mechanisms to the evidence in this repository,
in the shape a safety case takes. It is an argument, not a certificate:
score-aip was not developed under ISO 26262 processes, runs on the free QNX
SDP 8.0 (not QNX OS for Safety), drives a simulated car, and its QNX
timings come from QEMU. The section "What it does not show" lists what a
real programme would add.

The vocabulary comes from two standards. ISO 26262-6 (Annex D) splits
freedom from interference between software elements into timing and
execution, memory, and exchange of information. ISO/PAS 8800:2024 adds the
AI-specific view: output insufficiencies, systematic errors and random
hardware errors of AI elements.

## The claim [#the-claim]

> **G0.** The braking model's answers stay on time and come from an
> authentic, approved model that fits this computer, whatever the language
> model and other QM software do; and when the AI service itself fails, the
> safety loop learns it at once and falls back.

Assumptions:

- **A1.** QNX OS 8.0 gives each process its own address space and schedules
  threads by priority, preemptively.
- **A2.** The vehicle function that calls perception has a fail-safe for a
  missing answer (gentle braking, then a minimal-risk stop). `demo_drive`
  implements one; it is not part of the service.
- **A3.** The integrator sets each model's domain and time budget for their
  ECU (`models/deploy.conf`) and provisions the trusted public keys; private
  signing keys never reach the target.

## G1. Timing and execution [#g1-timing-and-execution]

*The language model and other QM work cannot make a perception answer late.*

| What could go wrong | Mechanism | Evidence |
|---|---|---|
| QM work delays a safety request | Safety requests are served inline by the resource manager thread at the client's priority (message-driven priority inheritance); QM models run on `SCHED_SPORADIC` workers with a CPU budget, pinned off the safety CPU with a `ThreadCtl` runmask | `demo_priority` (served at 30 = the client's 30), `demo_budget` (the LLM's CPU share under a priority-5 hog), `demo_mixed` (0 misses), `results/qnx-*/kernel_trace.md` (no preemption of a safety request; LLM workers only on CPU 1, from kernel timestamps) |
| A request runs past its deadline | `TimerTimeout()` on the client; the kernel's unblock pulse stops the model between layers or tokens and the client still gets an answer | `demo_deadline`, `tests/test_core.c` (cancel and partial results) |
| A model too slow for this ECU is deployed | Timing admission: activation measures the candidate here and refuses it when its p99 is over the integrator's budget | `tests/test_core.c` (`test_admission`), `tests/e2e_linux.sh` (perception-xl refused), `results/*/admission*.txt` |
| The service hangs and holds its clients | A heartbeat every 50 ms, gated on the core's lock; the supervisor kills and restarts the service after 500 ms without one, and kills one that never beats within 10 s of its start (a hang during start-up) | `demo_restart` (hang phase), `results/*/restart*.txt`; e2e (start-up hang) |
| Priority inversion inside the service | Priority-inheritance mutexes around shared state; inference runs outside the core lock | ThreadSanitizer in CI; the kernel trace |
| A runtime that cannot meet the safety lane's rules serves safety requests (ONNX Runtime allocates and runs code of its own inside a run) | Such a runtime is marked QM only; activation refuses it when the deployment config puts the package in the safety domain, and so does a load of a version activated earlier. It runs on one QM worker thread under the sporadic budget, starts no threads of its own, and is stopped at its client's deadline | `tests/e2e_onnx.sh` (both refusals, the 100 ms deadline), `tests/test_backends.c`; with ONNX Runtime 1.29.1, `tests/ort_real.sh` (no thread of its own, a run stopped inside it at the deadline) |

## G2. Memory [#g2-memory]

*No other software can corrupt the service's memory or use it to harm the
system.*

| What could go wrong | Mechanism | Evidence |
|---|---|---|
| A client writes into the service | The service is its own process (A1). Large inputs travel as single-use, read-only `shm_create_handle()` handles that only the service's pid can open; `scoreai_buf_seal()` makes the client's own mapping read-only too | `demo_shm`, `os/qnx/scoreai_transport_qnx.c` |
| Malformed input corrupts the service | Fixed-layout messages with checked sizes; no backend trusts sizes or offsets found in input data | `demo_fuzz` in every `make test`; 200,000 hostile messages under ASan and UBSan (docs/AUDIT.md) |
| A compromised service harms the system | After start-up one `procmgr_ability()` call denies and locks 30 abilities (spawn, fork, physical memory, I/O, interrupts, path space, setuid, ...); with `-X` also `prot_exec` and `prot_write_and_exec`, so no new code can be loaded or created | `status.txt` (`Lockdown:` line) and `nocode.txt` from the QNX run; `tests/test_nocode.c` for the Linux equivalent |
| Memory errors in our code | ASan, UBSan and TSan builds of every test in CI; gcc and clang static analysers and cppcheck | docs/AUDIT.md (findings A1 to A6) |

## G3. Exchange of information [#g3-exchange-of-information]

*Only authentic, approved models, and only trusted clients, reach the
safety lane; nothing is misread on the way.*

| What could go wrong | Mechanism | Evidence |
|---|---|---|
| A forged, edited or unknown-key model | Ed25519 signature over the manifest, SHA-256 of every file, the aggregate hash and the BOM (S-CORE package draft, with our fixes F1, F7, F9) | `demo_lifecycle`; the drive scenario refuses three tampered packages; `tests/test_pkg.c` |
| The store is poisoned or a name squatted | An identity binds only to an authentic copy (finding F9) | `tests/test_pkg.c` (poisoning, squatting, repair) |
| Space runs out on a small target, or freeing it breaks the way back | `remove` refuses the active version and the rollback target; a removed version keeps its hash, so it returns only with the same bytes; one `rename()` takes it out of the store before its files are deleted (finding F6) | `tests/test_pkg.c`, `tests/e2e_linux.sh`, codelab step 16 |
| A bad update stays active | Health check, then rollback to the approved last-known-good, never below the signed floor | `demo_lifecycle`; the drive scenario rolls back at 27 s |
| An infotainment app uses the safety lane | A custom ability, `scoreai/safety`, checked for every safety-model load against the kernel's record of the sender (`ConnectClientInfoAble()`) | `demo_safety_gate` |
| Unauthorised lifecycle operations | secpol permissions `load`, `invoke`, `lifecycle`, `admin`, checked on the message's sender | `demo_secpol` |
| Client and service of different releases | A HELLO handshake compares protocol versions on every connection and reconnection | `tests/test_core.c` (`test_hello`), `tests/e2e_linux.sh` |

## G4. Detection and recovery [#g4-detection-and-recovery]

*When the service fails, the safety loop knows at once, and service
resumes on its own.*

| What could go wrong | Mechanism | Evidence |
|---|---|---|
| The service crashes | The `-W` supervisor, woken by SIGCHLD, restarts it at once (a service that never came up is held back instead; a crash storm, five restarts within 10 s, is limited to two restarts a second, so it cannot take a CPU from the rest of the system); the client library reconnects and restores its sessions; calls fail fast in the gap, so the loop runs its fail-safe (A2) | `demo_restart`; `tools/measure_restart.sh` (Linux: back in about 5 ms, `results/linux-20261213/restart-0.6.3.txt`); the drive scenario's crash test (one fail-safe frame on Linux) |
| An idle safety loop misses the death | A channel with `_NTO_CHF_COID_DISCONNECT` receives a `_PULSE_CODE_COIDDEATH` pulse naming the connection when the service's channel is destroyed | `demo_death`, `results/*/death*.txt` |
| Nobody knows what went wrong | A black box in shared memory outlives the process; the next instance reports what was in flight and writes a post-mortem; an orderly stop leaves no report, so a report always means a crash or a hang | `scoreai status` (`Last crash:`), `scoreai blackbox`, the post-mortem files in `results/`; e2e (orderly stop) |

## G5. The AI elements themselves [#g5-the-ai-elements-themselves]

*In the terms of ISO/PAS 8800: the perception model's output
insufficiencies are bounded where the service can bound them.*

| What could go wrong | Mechanism | Evidence |
|---|---|---|
| A degraded sensor | The perception model has a `SENSOR_FAULT` class (fault recall 0.99); the vehicle function stops safely | the drive scenario blinds the sensor at 33 s |
| The runtime computes something other than the trained model | The C runtimes are checked against golden outputs from the training framework | `tests/test_backends.c` with `tests/golden` |
| The deployed model is not the approved one | Load resolves only the active, verified version; the reply reports the version | `tests/test_pkg.c`, `scoreai models` |
| An input outside what the model was trained on, answered as confidently as any other (an output insufficiency the model cannot report itself) | The signed operating-domain monitor checks every request before the model runs: trained bounds per input and a novelty network; every reply says inside or outside and why; `SCOREAI_F_IN_DOMAIN` or `monitor=enforce` refuses (`SCOREAI_EDOMAIN`) | `models/src/perception-1.0.0/monitor.json` (5,000 scans per condition: out-of-range speeds 100%, wider roads 96.4%, spray 31.5%, 0.1% false alarms), `demo_odd`, `test_core` |
| The vehicle function acts on such an answer | In the drive, an out-of-domain CLEAR is not used alone: the car moves only if a fixed rule on the scan finds its lane clear for 20 m; braking answers are followed | `check_drive.py --monitor` in the end-to-end test; the 23 s pedestrian case in the drive trace |
| The model's trained domain misses part of where the vehicle operates (found by the monitor: below 3 m/s) | A new version trained on the missing range, shipped through the signed lifecycle with its own monitor, admitted on the target, with a rollback | perception 1.1.0: missed brakes at creeping speeds 28% to 8.5% on the same scans, none lost at normal speeds (`compare-1.0.0.json`); `demo_odd -P` |
| A new version behaves differently on this car's inputs than in its tests | Shadow mode: the verified candidate runs on copies of every request the active version answers, on a QM worker, and never answers; the service compares their classes. A deployment rule (`shadow_frames=N`) refuses to activate it before N compared frames. The copy is taken after the active version answered, so no safety request waits for it | `tests/test_core.c` (the rule, the matrix, stopping at activation), `tests/e2e_linux.sh` (the CLI flow), the drive with `-S 1.1.0`: 1,850 scans compared beside 1.0.0, 87.6% agreement, 0 dropped, perception deadlines held (`results/linux-20261213/drive-shadow-0.6.18.txt`) |

Monitoring the inputs against the conditions the model was trained for is
how the operational design domain is kept at run time: ISO 34503:2023
specifies a taxonomy for an ODD's static and dynamic attributes and has a
clause on monitoring them, and recent work argues that a monitor restricted
to inputs that are clearly out of domain can be accurate enough to support
a SOTIF argument (Springer LNCS chapter, 2025, doi:10.1007/978-3-032-07132-3_12).
This monitor covers the attributes the model sees directly (speed, the
range of each beam) plus a learned novelty score; it does not cover road
geometry that stays inside every per-beam range (tunnel walls: 0.1%
caught, see below).

## What it does not show [#what-it-does-not-show]

- No ISO 26262 development process, safety plan or ASIL claim; the free QNX
  SDP 8.0, not QNX OS for Safety.
- Timings come from QNX in QEMU and a Linux reference, not from an
  automotive board (docs/ROADMAP.md, "QNX hardware run").
- The supervisor itself is not watched: on a real ECU a hardware watchdog
  or the system's launcher would restart it.
- The models were trained on synthetic data; validating perception in the
  real world, and the triggering conditions of ISO 21448 (SOTIF), are out
  of scope. perception-xl is an untrained test network.
- The operating-domain monitor misses conditions whose every input value is
  inside the trained range: tunnel walls 2.2 to 3.5 m away are caught 0.1%
  of the time while the model is wrong on 62% of them (19.4% false brakes).
  Five statistical detectors did no better (at most 6.6%); an explicit
  road-geometry attribute would be needed. Its rates are measured on the
  synthetic generator, not on real sensor data.
- The kernel-trace analysis is tested on a synthetic capture in the
  documented format until the QNX run's capture is in `results/`.

---

*From [docs/SAFETY_CASE.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/SAFETY_CASE.md) in the repository.*