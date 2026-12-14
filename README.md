<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/brand/twinlane-logo-dark-1200.png">
    <img alt="Twinlane" src="docs/brand/twinlane-logo-light-1200.png" width="440">
  </picture>
</p>

# Twinlane: a safety AI and an LLM co-pilot on one QNX OS 8.0 computer

Twinlane is the product; its code, its commands and this repository are
**score-aip**, the S-CORE AI Platform on QNX OS 8.0.

[![ci](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/actions/workflows/ci.yml)
[![release](https://img.shields.io/github/v/release/DhairyaPatel-Devloper/score-aip-qnx?sort=semver)](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/releases)
[![license](https://img.shields.io/badge/license-Apache--2.0-blue)](LICENSE)
![QNX OS 8.0](https://img.shields.io/badge/QNX%20OS-8.0-informational)

**Judging?** [docs/JUDGES.md](docs/JUDGES.md) maps each of the four
criteria to the code and the output that show it, in one page.

**Try it:** `./twinlane` runs the whole demo with one command: QNX OS 8.0 in
QEMU, a QNX board over ssh (`./twinlane install user@board`), or the same
code on Linux. **Read it:** [twinlane.dualmindlab.tech](https://twinlane.dualmindlab.tech)
has the docs with every diagram and endpoint, the drive recorded on QNX
replayed in your browser, and every result against its limit.

![On an ordinary operating system the brake decision waits behind the LLM; with Twinlane on QNX it has its own lane and the LLM keeps to a 20% CPU budget](docs/gallery/02-the-problem.png)

A car's computer has to run AI with very different stakes side by side. The
model that decides whether to brake must answer within milliseconds, every
time. The LLM co-pilot that explains the road can wait, but it should not
steal the CPU from anything that matters. Both models must be the ones the
manufacturer signed, and a bad update must be reversible.

In the demo the co-pilot is a language model of 449,760 parameters, trained
here and small on purpose so the whole demo runs in a QNX virtual machine
on a laptop. The service treats it the way it would treat a large one: it
answers token by token, can be stopped at a deadline with the tokens so far,
and gets a CPU allowance. Everything below that says "LLM" means that lane.

**score-aip** is one service that does this on QNX OS 8.0. It implements the
model execution and model lifecycle parts of the
[Eclipse S-CORE AI Platform](https://eclipse-score.github.io/score/main/features/ai_platform/)
feature request, which lists QNX as a priority-1 target, and it is built on
QNX message passing:

- **The urgent request never waits behind the slow one.** The brake model
  asks 50 times a second and needs its answer within 10 ms; the LLM may take
  400 ms. On QNX the thread that receives a request runs at the priority of
  the app that sent it, and safety requests never queue, so the brake model
  is served at its own priority even while the LLM is busy. The service reads
  its priority while serving and reports it: `cat /dev/score/status` shows
  `PRIO 30` and `FROM 30`.
- **A late answer is a wrong answer.** The app arms a kernel timeout
  (`TimerTimeout()`). When it fires, QNX tells the service with an unblock
  pulse; the model stops at its next layer or token, and the app still gets
  a clean reply, or the LLM tokens produced so far.
- **The LLM gets an allowance, not the whole CPU.** Its workers run under
  `SCHED_SPORADIC`: 20 ms of CPU per 100 ms at normal priority, then
  background priority until the allowance refills. Per-thread CPU clocks
  measure what every model really costs. Replies are deferred
  (`MsgReplyv()`), so a long generation never holds a service thread. An app
  can also start LLM requests asynchronously and get each answer as a QNX
  pulse, so one thread runs a 50 Hz safety loop and the LLM side by side.
- **A model is code, so it must be signed.** Every model is a versioned
  package with an Ed25519 signature, SHA-256 hashes and an AI bill of
  materials, following the S-CORE model package draft
  ([ai_platform PR #19](https://github.com/eclipse-score/ai_platform/pull/19)).
  A forged or edited update is refused; a broken one rolls back to the last
  approved version.
- **Least privilege per operation.** `load`, `invoke`, `lifecycle` and
  `admin` are permissions of a custom secpol class, checked for every message
  against what the kernel reports about the sender.
- **Only trusted apps get the safety lane.** If any app could open the brake
  model, an infotainment app could use up its sessions or hold it while the
  brake loop waits. The service creates its own QNX ability,
  `scoreai/safety`, and asks the kernel on every safety load whether the
  sender holds it (`ConnectClientInfoAble()`). The app never sends a flag
  the service would have to trust: the kernel answers for it.
- **A hijacked service can do little.** Once running, the service gives up
  30 abilities it never needs again (spawn, fork, physical memory, I/O ports,
  interrupts, new paths, setuid...) and locks them, so not even root can hand
  them back. With `-X` it also gives up `prot_exec` and
  `prot_write_and_exec`: from then on it can neither load a library nor make
  memory executable, so an attacker cannot bring code of their own.
- **If the AI service crashes, the car keeps braking safely.** Kill it with
  SIGKILL mid-drive: its supervisor (`score-aip -W`) starts a new one, and
  each app's client library reconnects and reloads its verified models on
  its next call. Calls fail fast in the gap, so the safety loop runs its
  fail-safe instead of waiting. On QNX a dead resource manager's pathname
  and pending messages are cleaned up by the kernel at once, which is what
  makes this quick. The supervisor is woken by the death itself (SIGCHLD),
  so on Linux the service is back about 5 ms after a crash, however soon
  after start-up it came (0.6.2 took 51 ms, and gave up after five quick
  crashes); a crash storm is slowed to two restarts a second, so a model
  that keeps killing the service cannot take a CPU from the rest of the car. The new instance reads the dead one's **black box**, a flight
  recorder in shared memory that outlives the process, and reports what
  was in flight: `Last crash: pid 31935 (v0.6.3) died after 0.3 s, killed
  by signal 9; in flight: planner for pid 31943`. An orderly stop leaves
  no report.
- **A frozen AI service is caught too.** A hung server is worse than a dead
  one: on QNX its clients stay blocked even past their deadlines, because
  the kernel waits for the server to answer the unblock. The service beats
  every 50 ms into shared memory the supervisor watches; after 500 ms
  without a beat (stopped, or its core's lock deadlocked) the supervisor
  kills and restarts it, which releases every client. Linux reference:
  `scoreai freeze` at 200 Hz, perception back 0.55 s later, and the black box
  says `hung, no heartbeat for 550 ms`. (Before: a frozen service held its
  clients forever.)
- **A model too slow for this computer is refused before it can miss a
  deadline.** A signature says who made a model, not whether it fits the
  ECU. Activation runs the new version here first and refuses it if its p99
  is over the integrator's budget: `activate: BUDGET_EXCEEDED (refused: p99
  9.3 ms over the 2.0 ms budget; p50 7.6 ms, 20 runs)` for an
  8.5-million-parameter perception network, while perception 1.0.0 is
  admitted at 30 us. The active version stays.
- **The safety loop learns the moment the service dies.** On QNX a
  `_PULSE_CODE_COIDDEATH` pulse names the dead connection as soon as the
  service's channel is destroyed, so the loop can brake gently before its
  next frame is even due (`demo_death`; Linux reference: told within 2 ms by
  `POLLHUP`).
- **The model says when an input is outside what it was trained on.** A
  network answers everything with the same confidence: perception was
  trained on 3 to 35 m/s and at 38.6 m/s it calls an obstacle that needs
  BRAKE "CLEAR". Its package now carries a signed operating-domain monitor
  (the trained range of every input plus a small novelty network), and
  every answer comes back with the verdict: `OUTSIDE: ego_speed 38.62 m/s
  above the trained 35.08`. Out-of-range speeds are caught every time,
  wider roads 96% of the time, with 0.1% false alarms; a client or the
  integrator can have such inputs refused before the model runs. Turned on
  in our own drive, it showed the car crawling towards a pedestrian on an
  untrained CLEAR; now the car holds (`demo_odd`, the 23 s mark below).
  `tools/aipkg.py domain models/packages/perception-1.0.0` prints what the
  model was trained on.
- **And the gap it found gets closed the way a car would get it.** The
  monitor showed perception had never been trained below 3 m/s. Version
  1.1.0, trained down to standstill, misses 8.5% of brakes at creeping
  speeds instead of 28% (no loss at normal speeds), and ships as a signed
  package: verified with its monitor, admitted on this computer, activated,
  with a rollback to 1.0.0 (`demo_odd -P models/packages`).
- **A new model proves itself before it drives.** A signature says who
  built a model and the timing admission says it is fast enough; neither
  says it answers right on this car's inputs. In shadow mode (`scoreai pkg
  shadow perception 1.1.0`) the new version gets a copy of every request
  the active one answers, runs on a QM worker and never answers, and the
  service compares the classes they pick. A deployment rule
  (`shadow_frames=N`) can refuse the activation until N frames have been
  compared. In the reference drive, 1.1.0 compared 1,850 scans beside
  1.0.0, dropped none and agreed on 87.6%, most often saying CAUTION where
  1.0.0 said CLEAR; the brake loop never waited for it.
- **ONNX models run too, in the QM lane.** S-CORE names ONNX Runtime for
  non-safety work, and QNX lists it among the runtimes ported to QNX. The
  service opens any ONNX Runtime from 1.14 on at start-up, before it gives
  up its privileges. It hands the runtime the verified model bytes, never a
  path, and runs it on one thread inside the QM allowance. A run that
  passes its client's deadline is stopped inside the runtime. An ONNX model
  in the safety lane is refused, because ONNX Runtime allocates memory
  while it runs. `perception-onnx` is the brake network exported to ONNX:
  with the real ONNX Runtime 1.29.1 it picks the same class as the
  built-in network for 64 of 64 test vectors, scores within 7.6e-06, and a
  run that would take 48 minutes stops 104 ms after a 100 ms deadline
  (`tests/ort_real.sh`, run in CI on request).

Category: **Automotive & Mobility**. Team: Dhairya Patel, Harsh Bhanushali.

## Why it matters

- **Cars are folding many computers into a few.** Some premium cars carry
  150 or more electronic control units, and new architectures move their
  functions onto a few central computers
  ([McKinsey](https://mckinsey.com/industries/semiconductors/our-insights/getting-ready-for-next-generation-ee-architecture-with-zonal-compute)).
  A brake model and a language model then share one CPU, and only the
  operating system can stop the slow one from delaying the urgent one.
- **QNX is already in those cars:** more than 275 million vehicles
  ([QNX, December 2025](https://www.accessnewswire.com/newsroom/en/electronics-and-engineering/qnx-embedded-technology-now-powering-more-than-275-million-vehicles-on-1117036)).
  score-aip uses only what QNX OS 8.0 ships.
- **A model update is a regulated software update.** UN Regulation No. 156
  asks a vehicle to protect the authenticity and integrity of software
  updates and, when an over-the-air update fails, to restore the previous
  version or reach a safe state
  ([EUR-Lex](https://eur-lex.europa.eu/eli/reg/2021/388/oj)). score-aip
  gives AI models both on the computer: signatures and hashes checked before
  activation, and a rollback to the last approved version. Compliance is
  the manufacturer's process; this is the mechanism it needs.
- **AI safety now has an automotive standard.** ISO/PAS 8800 (December
  2024) covers unsafe behaviour of AI elements in road vehicles, including
  their output insufficiencies ([ISO](https://www.iso.org/standard/83303.html)).
  The operating-domain monitor and the timing admission are mechanisms of
  that kind, argued in [docs/SAFETY_CASE.md](docs/SAFETY_CASE.md).

![Live drive dashboard: the 64-beam scan the perception model sees, the brake decision, latency against the 10 ms deadline, the planner's advice and every lifecycle decision](docs/img/dashboard-linux-brake.png)

*The live dashboard, here from the Linux development build. On QNX it is
served by the target itself (`scripts/qnx_run.sh live`).*

## The demo in 40 seconds

`demo_drive` drives a simulated car at 50 Hz on one score-aip service:

| Time | What happens | What the platform does |
|---|---|---|
| always | Every 20 ms the forward range scan goes to the perception model | Safety domain: served inline at priority 30, 10 ms deadline; its class drives the brakes, a more severe one at once, a milder one only after 500 ms of agreement |
| every 1 s | The LLM planner writes advice for the current scene | QM domain: sporadic workers, 400 ms deadline, partial results allowed |
| always | Two assistant clients hammer the same planner | Their load stays in the QM budget |
| 0 s | Perception 1.1.0 starts in shadow beside 1.0.0 (`-S 1.1.0`) | It gets a copy of every scan 1.0.0 answers, runs on a QM worker, never answers |
| 8 s | A forged `planner 1.0.0` with different bytes is pushed | Refused at register: `IDENTITY_CONFLICT` |
| 11 s | A package whose model was edited after signing | Refused at verify: `HASH_MISMATCH` |
| 14 s | A package signed by an unknown key | Refused at verify: `SIGNATURE_INVALID` |
| 17 s | Signed planner 1.1.0 is installed | Verified, activated; clients reload |
| 27 s | Its health check fails (injected) | Rolled back to the approved last-known-good 1.0.0 |
| 23 s | The car has slowed to walking pace, a pedestrian 13 m ahead | Below its trained speeds perception's answers are flagged; outside that domain a CLEAR needs the scan to show the lane clear for 20 m, so the car holds |
| 33 s | The sensor is blinded for 1.5 s | Perception says `SENSOR_FAULT`; minimal-risk stop |
| 37 s | The shadow's report | 1.1.0 agreed with 1.0.0 on 87.6% of 1,850 scans, most often CAUTION where 1.0.0 said CLEAR |
| 38 s | The AI service is killed with SIGKILL (`-K 38`) | Supervisor restarts it; clients reconnect and reload; the gap runs the fail-safe |

On the Linux development build (2 vCPU) every run so far had **0 deadline
misses and 0 collisions**, but the latency tail moves from run to run: p99
between 0.08 and 3.8 ms, worst cases up to 7.8 ms against the 10 ms deadline.
That is the problem QNX solves: a Linux socket cannot pass the client's
priority to the service thread, so it competes with the LLM workers. QNX
results come from `scripts/qnx_run.sh test` into [`results/`](results/) and
[docs/RESULTS.md](docs/RESULTS.md).

![The same dashboard just after the crash test: the service was killed with SIGKILL at 38 s and perception answered again 30 ms later](docs/img/dashboard-linux-crash.png)

*Crash test at 38 s: the decisions list shows the kill and the recovery, and
"Crash recovery" sums it up.*

![The dashboard at 23 s: the car at 6 km/h behind a pedestrian 13 m ahead; under the scene, in amber, "Outside its training: ego_speed 1.62 m/s below the trained 2.92. Holding: lane occupied."; the decisions list records perception leaving its trained domain](docs/img/dashboard-linux-domain.png)

*23 s, release 0.6.0: below the speeds it was trained on, perception's
answers are flagged, so its CLEAR is not trusted alone and the car holds
behind the pedestrian.*

## Quick start

### One command

| Command | What it does |
|---|---|
| `./twinlane` | QNX OS 8.0 in QEMU if the QNX SDP 8.0 is installed, else the Linux build |
| `./twinlane qnx` | Checks this computer, makes the QNX image if missing, builds with `qcc`, boots QNX, starts the service and the drive, opens the dashboard served by QNX |
| `./twinlane linux` | The same drive on Linux, dashboard at http://localhost:8080 |
| `./twinlane install HOST` | Builds for a QNX OS 8.0 board, copies it over ssh, starts it there (`ARCH=aarch64le` for a Raspberry Pi) |
| `./twinlane test` | The full QNX run: every demo and benchmark, written to `results/qnx-<date>/` |
| `./twinlane check` | Only checks what the QNX path needs, with the fix for each item |

The QNX path needs the QNX SDP 8.0 (free for non-commercial use,
[qnx.com/getqnx](https://qnx.com/getqnx)), `qemu-system-x86`, `mtools` and
`dosfstools`; the Linux path needs `gcc` and `make`.

### Linux (any x86-64 machine, about two minutes)

```sh
make && make test                   # build, 595 unit checks, end-to-end suites
make codelab-check                  # run docs/CODELAB.md as written, check its outputs
scripts/linux_demo.sh               # the drive scenario in the terminal
scripts/linux_demo.sh web           # the same, dashboard at http://localhost:8080
```

One demo by hand: `scripts/run_demo.sh demo_lifecycle` (or `demo_stress`,
`demo_deadline`, ...; `sudo` for `demo_secpol`). It starts a private service
the way the tests do: the repository's trust key (`-K models/trust`),
`models/deploy.conf`, and the packages the demo loads. A service started with
no options trusts no key, so it refuses every package and says so in its
first log line.

### QNX OS 8.0 in QEMU

```sh
source ~/qnx800/qnxsdp-env.sh
mkqnximage --type=qemu --arch=x86_64 --build      # once, in /tmp/qimg
scripts/qnx_run.sh all     # build with qcc, boot QNX, run every demo, collect results/qnx-<date>/
scripts/qnx_run.sh live    # boot QNX with the dashboard served to http://localhost:8080
```

[docs/RUNBOOK_QNX.md](docs/RUNBOOK_QNX.md) has every step and the expected
output. [docs/CODELAB.md](docs/CODELAB.md) walks through building your own
safety and QM models on score-aip in about 62 minutes.

## Review it in ten minutes

1. **Watch the run on QNX:** the video (link in [docs/DEVPOST.md](docs/DEVPOST.md)),
   or a replay of a recorded run in your browser (`tools/make_replay.py`).
2. **Check the QNX evidence** in `results/qnx-*/`: `build.log` (the `qcc`
   build), `status_file.txt` (the live service read with `cat`, perception at
   `PRIO 30` from a priority-30 client), `priority.txt`, `budget.txt`,
   `check_drive.txt`, `restart.txt` (the service SIGKILLed mid-use and back),
   `status_restarted.txt` (its black box report), `safety_gate.txt` (the
   kernel-checked safety lane) and `results.txt`.
3. **Read the QNX core:** [os/qnx/aip_server_qnx.c](os/qnx/aip_server_qnx.c),
   starting with the two rules at the top, then `qnx_devctl()`,
   `qnx_unblock()` and `qm_complete()`.
4. **Run it without QNX:** `make && make test && scripts/linux_demo.sh web`.
5. **Build on it:** the [codelab](docs/CODELAB.md) takes a model file to a
   signed, deadline-bound, access-controlled service that says what its
   model was trained on, and lets a new version prove itself in shadow, in
   about 62 minutes. CI runs every command in it
   as written and checks every output it shows (`make codelab-check`).

## How it works

```mermaid
flowchart LR
    P["Perception app<br/>priority 30, every 20 ms"]
    PL["LLM planner app<br/>QM, every second"]
    A["Assistant apps<br/>QM, best effort"]
    subgraph svc ["score-aip: one QNX resource manager at /dev/score/aip"]
        RX["Receiving thread<br/>runs at the sender's priority"]
        Q["QM queue<br/>client priority, then deadline"]
        W["SCHED_SPORADIC workers<br/>20 ms CPU per 100 ms"]
        MLP["MLP runtime"]
        LLM["Tiny-LLM runtime"]
        PK[("Signed packages<br/>verify, activate, roll back")]
    end
    P -- "devctlv + TimerTimeout" --> RX
    PL --> RX
    A --> RX
    RX -- "safety: inline, no queue" --> MLP
    RX -- "QM: deferred reply" --> Q --> W --> LLM
    PK -.-> MLP
    PK -.-> LLM
```

Every app talks to one service through QNX message passing. A safety
request is run by the thread that received it, at the sender's priority, and
answered before that thread takes anything else. A QM request is queued and
answered later from a budgeted worker. Models come only from signed packages.

## Where QNX does the work

| Need | QNX mechanism | Code |
|---|---|---|
| Serve a safety request at its client's priority | Message-driven priority inheritance in the resmgr thread pool, shown by reading `sched_curpriority` while serving (`PRIO`/`FROM` in `cat /dev/score/status`, checked by `demo_priority`) | `os/qnx/aip_server_qnx.c`: `main()` (`thread_pool_create`), `do_invoke()`; `aip_platform_cur_prio()` |
| Stop a late request and still reply | Client `TimerTimeout(SIGEV_UNBLOCK)`; server `io_unblock` with `MsgInfo()` / `_NTO_MI_UNBLOCK_REQ` | `os/qnx/scoreai_transport_qnx.c`: `aipc_call()`; server: `qnx_unblock()` |
| Long LLM jobs without holding a server thread | `_RESMGR_NOREPLY` and a later `MsgReplyv()` | `do_invoke()`, `qm_complete()` |
| Bound the LLM's CPU use | `SCHED_SPORADIC` workers (budget, period, low priority), confined to their own CPU with a `ThreadCtl()` runmask (`-Q cpu=1`); `demo_budget` measures the LLM's share with a priority-5 hog on every CPU | `os/qnx/aip_platform_qnx.c`: `aip_platform_start_qm_worker()`; `demo/demo_budget.c` |
| Know what each model really costs | Per-thread CPU clock (`CLOCK_THREAD_CPUTIME_ID`) read around every runtime call; QNX 8.0 has no adaptive partitioning and points to sporadic scheduling plus per-thread runtime clocks instead | `core/aip_core.c`: `run_job()` |
| One thread for a safety loop and the LLM | `scoreai_invoke_async()`: the answer is a pulse (`MsgDeliverEvent()`) of a secure event the client registered with `MsgRegisterEvent()`, ticket in the value (`SIGEV_MAKE_UPDATEABLE`); the app's channel has `_NTO_CHF_FIXED_PRIORITY` so a low-priority pulse cannot lower its loop | `os/qnx/aip_server_qnx.c`: `do_invoke_async()`, `async_finish()`; `demo/demo_async.c` |
| Only trusted apps may open the safety model | A custom ability made by the service, `procmgr_ability_create("scoreai/safety")`, checked on every safety load with `ConnectClientInfoAble()` against what the kernel keeps for the sender; `demo_safety_gate` drops it in a child, which is refused perception, keeps the planner and cannot take the ability back | `os/qnx/aip_server_qnx.c`: `safety_gate_init()`, `safety_allowed()`; `demo/demo_safety_gate.c` |
| Give up privilege once running | One `procmgr_ability()` call with `PROCMGR_AOP_DENY \| PROCMGR_AOP_LOCK` for root and non-root drops 30 abilities after start-up; `-X` also drops `prot_exec` and `prot_write_and_exec` (no new code) | `os/qnx/aip_server_qnx.c`: `lockdown()`, `os/qnx/aip_nocode_qnx.c` |
| Know what a crashed service was doing | A lock-free ring in a named shared-memory object (`/dev/shmem`) that outlives the process; the supervisor passes the exit signal on; the next instance writes a post-mortem, `scoreai blackbox` reads the ring | `core/aip_blackbox.c`, `core/aip_supervise.c` |
| Survive a crash of the AI service | The kernel drops a dead resource manager's pathname and fails its clients' messages at once (`ESRCH`); a `posix_spawn()` supervisor restarts it, and the client library reconnects and restores sessions | `core/aip_supervise.c`, `client/scoreai.c` (`reconnect_locked()`), `demo/demo_restart.c` |
| Survive a hang of the AI service | A frozen server keeps reply-blocked clients waiting (`_NTO_CHF_UNBLOCK`); the service beats into a shared-memory object every 50 ms after a `pthread_mutex_trylock()` of its core lock, and the supervisor kills it after 500 ms without a beat, which releases every client | `core/aip_heartbeat.c`, `core/aip_supervise.c` |
| Know the instant the service dies | A channel created with `_NTO_CHF_COID_DISCONNECT` gets a `_PULSE_CODE_COIDDEATH` pulse carrying the connection ID when the service's channel is destroyed; `scoreai_connection_fd()` gives the library's connection to match | `demo/demo_death.c` |
| No priority inversion inside the service | The core's locks use `PTHREAD_PRIO_INHERIT`, QNX's default for mutexes | `core/aip_util.c`: `aip_mutex_init_pi()` |
| Clients must not serialise | Attribute lock released around inference | `qnx_devctl()` |
| Reclaim a client that dies | `close_ocb` callout | `qnx_close_ocb()` |
| Per-operation least privilege | `secpol_get_permission()`, `secpol_check_permission()` on `_msg_info` | `os/qnx/aip_access_qnx.c` |
| Large inputs without copies | `shm_open(SHM_ANON)`, `shm_create_handle()` for the service PID, `shm_open_handle()` | `aipc_buf_alloc()`, `aipc_buf_handoff()`, `map_handle()` |
| Prove it with the kernel's own clock | The instrumented `procnto` records every thread state change; the service adds user events (`trace_logi()`, `trace_logf()`: request from client pid/tid, job start and done, unblock pulse). `tracelogger` captures 2 s of the benchmark and `tools/kernel_trace.py` reads back how long each perception client was blocked, whether anything preempted its request, and which CPUs the LLM ran on | `aip_platform_trace()`, `trace_identity()`, `tools/kernel_trace.py` |
| Inspect it from any shell | A second resmgr pathname: `cat /dev/score/status` renders live models, latency and packages | `status_read()`, `render_status()` |
| Log like a QNX service | slogger2 (`slog2_register`, `slog2f`); `slog2info -b score-aip` | `slog_init()` |

[docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) explains the design and the two
rules that keep deferred replies safe when QNX reuses a receive ID.

## S-CORE alignment

| S-CORE AI Platform requirement | Status |
|---|---|
| `workloads_execution`: run ML workloads | Native MLP and tiny-LLM runtimes on verified bytes |
| `static_backend`: backends chosen at build time | `make BACKENDS="stub mlp llm onnx"` |
| `safety_backends`, `agent_execution`: criticality and budgets | Safety domain inline at client priority; QM domain on sporadic workers |
| `model_verification`, `model_lifecycle` | PR #19 lifecycle: register, verify, activate, rollback, load; plus approve, and remove (our finding F6) |
| `qnx_linux_support` | Same core and API on QNX (resmgr) and Linux (socket) |
| `observability` | Per-model p50/p99 and CPU time, `cat /dev/score/status`, `scoreai top`, slogger2, kernel trace checked by `tools/kernel_trace.py` |
| `embedded_efficiency` | No allocation per request in the runtimes; small static models |

Details, tests per requirement and what is out of scope:
[docs/SPEC_MAPPING.md](docs/SPEC_MAPPING.md). Our review of the package draft,
with nine concrete findings, is in [docs/UPSTREAM.md](docs/UPSTREAM.md). Fixes
for three of them are open upstream as [eclipse-score/ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34), and the codelab is open in QNX's
official codelabs as [qnx/codelabs#146](https://github.com/qnx/codelabs/pull/146).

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
- `make test` checks the ONNX Runtime adapter against a stand-in library
  with the same C API (`tests/fake_ort.c`). The real library is checked
  only on request, in CI (`.github/workflows/onnx-check.yml`): ONNX
  Runtime 1.29.1 on Linux passed every check in both runs, 10 of 10 and
  then 11 of 11 (`results/onnxruntime-20261214/`). The QNX image has no ONNX Runtime
  until QNX's port is built for it.
- The operating-domain monitor's rates are measured on the synthetic
  generator the model was trained on. It does not catch tunnel walls (every
  value stays inside its trained range): 0.1%, while the model is wrong on
  62% of those scans. The table is in
  [monitor.json](models/src/perception-1.0.0/monitor.json) and the
  [changelog](docs/CHANGELOG.md).

## Versions

Releases follow [Semantic Versioning](https://semver.org): the current one
is **0.6.22**, protocol 5 ([changelog](docs/CHANGELOG.md), with a measured
"better than" table for each release; [how releases are cut](docs/RELEASING.md)). The
version lives in one header, every connection checks it, and a client and a
service from different protocols refuse each other instead of misreading.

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

[For judges](docs/JUDGES.md) ·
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
[Audit](docs/AUDIT.md) ·
[Safety argument](docs/SAFETY_CASE.md) ·
[Changelog](docs/CHANGELOG.md) ·
[Releasing](docs/RELEASING.md)

## Licences and credits

Apache-2.0. Vendored: jsmn (MIT), Monocypher (BSD-2-Clause or CC0), the
S-CORE model package schema (Apache-2.0). The tiny-Llama runtime follows
Andrej Karpathy's llama2.c (MIT). See [third_party/README.md](third_party/README.md).
