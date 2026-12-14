# Devpost submission

Copy-ready text for the submission form. Category: **Automotive & Mobility**.

## Project name

Twinlane

## Thumbnail

`docs/brand/twinlane-thumb.png` (1200 x 800). The logo and the social card
are in `docs/brand/` (`docs/BRAND.md`).

## Gallery

Upload `docs/gallery/01-twinlane.png` to `12-try-it.png`, in order, with
these captions:

1. Twinlane: a safety AI and an LLM co-pilot on one QNX OS 8.0 computer.
2. The problem: on an ordinary operating system the brake decision waits behind the LLM.
3. When things go wrong: the software crashes or a forged model arrives, and the brake keeps going.
4. The live dashboard, served by QNX from the target, replaying the drive recorded on QNX OS 8.0.
5. Every result of the QNX run on one chart, each against its limit.
6. 2,092 brake answers in the 42 s drive on QNX OS 8.0, none late against the 10 ms deadline.
7. The faults injected in the drive, and how fast each was handled.
8. How it works: one QNX service, two lanes.
9. Why QNX: the kernel mechanisms Twinlane is built on, each with what it measured.
10. The same code on Linux and on QNX: what the operating system adds.
11. Every model update is signed, timed on this computer, shadowed and reversible.
12. Try it in one command.

## Tagline

Twinlane: one QNX service runs a car's safety AI and its LLM co-pilot side by side: the
safety model answers at its caller's priority within a hard deadline, the LLM
gets a CPU budget, and every model is a signed package you can roll back.

## Inspiration

Cars are becoming computers that run AI with very different stakes on the
same chip. A perception model that decides whether to brake must answer in
milliseconds, every time. An LLM co-pilot that explains the road is welcome
but optional, and it is hungry: give it the CPU and it will take all of it.
Both must be exactly the models the manufacturer signed, and a bad update
must be reversible.

(Our co-pilot is a small language model, 449,760 parameters, trained by us
and small on purpose so the demo runs in a QNX virtual machine. The service
handles it as it would a large one: token by token, stoppable at a deadline,
on a CPU allowance.)

This is where cars are heading. Some premium cars carry 150 or more
electronic control units, and new architectures move their functions onto a
few central computers (McKinsey). QNX runs in more than 275 million
vehicles (QNX, December 2025). UN Regulation No. 156 asks that software
updates be authentic and intact and that a failed over-the-air update can be
undone, and ISO/PAS 8800 (December 2024) is the first automotive standard
on the safety of AI. Sources: docs/JUDGES.md in the repository.

QNX SDP 8.0 is the foundational operating system of Eclipse S-CORE, the
industry's open core stack for software-defined vehicles. S-CORE's AI
Platform feature request names QNX as its first target and describes model
execution, verification and lifecycle, but the upstream repository holds
template code only. We built that piece on QNX, and we built it the way QNX
is meant to be used.

## What it does

`score-aip` is a QNX resource manager at `/dev/score/aip` that owns every AI
model on the machine. Applications call it through `libscoreai`.

**Proven on QNX OS 8.0.** Built with `qcc` from QNX SDP 8.0 and run on QNX
OS 8.0 in QEMU (x86-64, 2 vCPUs, KVM) by one command, `./twinlane test`: 26
of 26 steps pass and 21 of 21 checks on the recorded drive
(`results/qnx-20261214-1801`). In a 42 s drive with two clients loading the
LLM, 2,092 brake answers and none late against the 10 ms deadline (p99
0.720 ms, worst 1.581 ms); every one served at its client's priority, 30,
where the same code on Linux serves it at 0; the LLM held to its 20% CPU
budget beside a priority-5 hog on every CPU (Linux: 8%); and the QNX
kernel's own trace shows 0 of 100 brake requests preempted. Every number,
next to the Linux run: docs/RESULTS.md, or https://twinlane.dualmindlab.tech/docs/results.

- **Safety models** (domain chosen by the integrator, not the model author)
  are served inline by the resource manager thread that receives the
  request, which runs at the client's priority. The service reads its own
  `sched_curpriority` while serving and reports it, so priority inheritance
  is visible in `cat /dev/score/status` (`PRIO 30`, `FROM 30`). A deadline set with
  `TimerTimeout()` reaches the service as a kernel unblock pulse; the job
  stops at its next layer or token and the client still gets a clean
  `ETIMEOUT`.
- **QM models** such as the LLM planner run on `SCHED_SPORADIC` workers: a
  budget per period at one priority, background priority after it.
  Per-thread CPU clocks measure what every model costs, and `demo_budget`
  shows the LLM keeping its budget with a priority-5 hog on every CPU. Their
  replies are deferred (`_RESMGR_NOREPLY`, later `MsgReplyv()`), so a long
  generation never holds a service thread. With a deadline, the caller gets
  the tokens produced so far.
- **Every model is a signed package** in the S-CORE draft format: Ed25519
  over the manifest, SHA-256 per file and aggregate, an AI bill of materials,
  staged install, atomic activation, approved last-known-good, rollback with
  a signed floor.
- **Least privilege per operation:** `load`, `invoke`, `lifecycle` and
  `admin` are permissions of a custom secpol class, checked against the
  kernel's `_msg_info` for every message.
- **Only trusted apps get the safety lane:** the service creates its own
  QNX ability, `scoreai/safety` (`procmgr_ability_create()`), and asks the
  kernel on every safety-model load whether the sender holds it
  (`ConnectClientInfoAble()`). An infotainment app without it is refused the
  brake model but still gets the LLM, and cannot give itself the ability
  back once its launcher locked it out.
- **A hijacked service can do little:** once running, the service denies
  and locks 30 abilities it never needs again (spawn, fork, physical memory,
  I/O, interrupts, new paths, setuid...). Not even root can give them back.
  With `-X` it also drops `prot_exec` and `prot_write_and_exec`, so it can
  never again load a library or make memory executable.
- **Crash recovery:** kill the AI service with SIGKILL mid-drive and the car
  keeps braking safely. A supervisor (`score-aip -W`) restarts it, the
  client library reconnects and reloads the verified models on the next
  call, and calls fail fast in the gap so the safety loop runs its
  fail-safe. QNX cleans up a dead resource manager at once, and the
  supervisor is woken by the death itself, which is what makes the gap
  short: on Linux the service is back about 5 ms after a crash.
- **Hang recovery:** a frozen service is worse than a dead one, because on
  QNX its clients stay blocked past their deadlines while the kernel waits
  for it to answer the unblock. The service beats every 50 ms into shared
  memory the supervisor watches; after 500 ms without a beat the supervisor
  kills and restarts it, which releases every client.
- **A black box:** the service records every request in a lock-free ring in
  shared memory that outlives the process. The restarted service reads the
  dead one's ring and reports what it was doing: "killed by signal 9; in
  flight: planner for pid 4419", plus a post-mortem with every event,
  including each time perception's input left its trained domain and came
  back. `scoreai blackbox` reads it at any time.
- **A model too slow for the car's computer is refused:** activation runs
  a new version on the target first and refuses it if its p99 is over the
  integrator's budget. An 8.5-million-parameter perception network is
  refused at 8 to 16 ms against a 2 ms budget; the real one is admitted at
  30 us. The active version stays.
- **The safety loop learns at once that the service died:** a QNX channel
  with `_NTO_CHF_COID_DISCONNECT` gets a `_PULSE_CODE_COIDDEATH` pulse the
  moment the service's channel is destroyed, before the loop's next frame
  is due.
- **The model says when an input is outside what it was trained on:** each
  package can carry a signed operating-domain monitor, the trained range of
  every input plus a small novelty network. The service checks every request
  before the model runs and every answer says inside or outside, and why:
  `ego_speed 38.62 m/s above the trained 35.08`, where the model had just
  called an obstacle that needs BRAKE "CLEAR". Measured on 5,000 scans per
  condition: out-of-range speeds caught every time, wider roads 96%, spray
  32%, 0.1% false alarms. A client or the integrator can have such inputs
  refused before the model runs.
- **A new model proves itself in shadow before it drives:** `scoreai pkg
  shadow perception 1.1.0` gives the new version a copy of every request
  the active one answers, on a QM worker, and it never answers; the service
  compares the classes they pick. A deployment rule can refuse the
  activation until it has been compared on N frames. In the QNX drive,
  1.1.0 compared 1,901 scans beside 1.0.0, dropped none and agreed on
  88.0%, while the brake loop kept every deadline.
- **The kernel checks our numbers:** the service writes each request's
  client, start, end and deadline unblocks into the QNX kernel trace; a
  2 s `tracelogger` capture is read back by `tools/kernel_trace.py`, which
  reports from kernel timestamps alone how long each perception client was
  blocked, whether anything preempted it, and which CPUs the LLM ran on.
- **Real versioned releases:** SemVer with one version source, a handshake
  that refuses a client and a service from different protocols, and a
  release workflow that tests and publishes every tag.

The demo drives a simulated car at 50 Hz: perception drives the brakes, the
LLM advises, two assistant clients hammer the same LLM, and a timeline pushes
three forged packages (all refused), installs a signed upgrade, rolls it back
after an injected health failure, and blinds the sensor (classified
`SENSOR_FAULT`, minimal-risk stop). When the car slows to walking pace behind
a pedestrian, the monitor flags perception's answers as outside its trained
speeds, so its CLEAR is not trusted alone and the car holds. A dashboard served by QNX itself shows the
64 beams the model sees, latency against the deadline, the LLM's advice and
every lifecycle decision.

## How we built it

- **C on QNX's own APIs:** resource manager and thread pool, `devctlv()`,
  `TimerTimeout()`, unblock pulses, deferred `MsgReplyv()`, `SCHED_SPORADIC`,
  libsecpol, `shm_create_handle()`, `trace_logi()`, slog2, a second pathname
  (`/dev/score/status`) whose read handler renders live state, per-thread
  CPU clocks (`CLOCK_THREAD_CPUTIME_ID`, QNX 8.0's recommended companion to
  sporadic scheduling now that adaptive partitioning is gone) and
  `sched_curpriority` to prove inheritance.
- **Real models, trained by us:** a perception MLP (16,964 parameters, 0.92
  accuracy, 0.99 fault recall) on synthetic range scans, and a 450k-parameter
  character-level Llama planner. Our C runtimes reproduce PyTorch's greedy
  output exactly on 40 golden prompts, and allocate nothing per request.
- **ONNX Runtime for QM models:** an adapter for any ONNX Runtime from 1.14
  on (the version QNX's port can build), opened before the service gives up
  its privileges, run on one thread inside the QM allowance, stopped at the
  client's deadline with `RunOptionsSetTerminate()`, and refused in the
  safety lane because it allocates while it runs. Against the real ONNX
  Runtime 1.29.1 it picks the same class as our built-in network for 64 of
  64 test vectors, and a run that would take 48 minutes stops 104 ms after a
  100 ms deadline.
- **The S-CORE package draft** (ai_platform PR #19): manifest, aggregate
  hash, register/verify/activate/rollback/load, the same error codes, and its
  JSON schema in our tests; plus remove, our finding F6, which frees space
  on a small target without losing the way back or a version's meaning.
- **One core, two transports:** the same core and API on Linux (UNIX socket)
  for development and CI, so the QNX build's differences are measurable.
- **Verification:** 595 unit checks, 100,000 hostile inputs to the
  perception model and its domain monitor under the sanitizers, end-to-end tests of every demo, the
  codelab run in CI exactly as written (every command, every output shown),
  AddressSanitizer, UndefinedBehaviorSanitizer and ThreadSanitizer, a fuzzer
  for both transports, and a compile check of every QNX source against a stub
  sysroot written from the QNX 8.0 docs, all in GitHub Actions. An audit
  (docs/AUDIT.md) added gcc's and clang's static analysers, cppcheck and
  200,000 hostile messages under the sanitizers: five small bugs fixed.

## Challenges we ran into

- **Deferred replies and reused receive IDs.** QNX gives a client thread the
  same `rcvid` for its next request. If anything but the job's own thread
  replied (for example the default unblock handler's `EINTR`), the next
  request could get the previous one's answer. We wrote down two rules and
  built the server around them (docs/ARCHITECTURE.md).
- **One slow client serialising everyone.** The resmgr layer locks the
  device's attribute structure around each handler; inference must run with
  it released.
- **Races only a sanitizer sees.** ThreadSanitizer found a use-after-free when
  a client disconnects instantly and a non-atomic shutdown flag; both fixed.
- **Monitoring what the model was not trained on, honestly.** Out-of-range
  speeds are easy; tunnel walls are not. Every value of a tunnel scan stays
  inside its trained range, and the five statistical detectors we tried
  (input-space and feature-space Mahalanobis, PCA residual, softmax
  confidence, energy) caught at most 6.6% of them, while the model is wrong
  on 62%. We ship the bounds and an autoencoder, publish the miss, and name
  the fix: an explicit road-geometry attribute.
- **Running our own codelab exactly as written.** Once CI ran every command
  of the codelab in one shell, as a reader pasting them would, it failed at
  step 5: the install ran before the service was listening. Fixing that
  turned up three bugs in crash handling: the supervisor held back, and
  after five tries gave up on, a service that crashed soon after starting
  fine; an orderly stop was reported as a crash; crash reports were cut
  mid-word. Measuring the fix found a fourth: every restart waited up to
  50 ms for the supervisor's next poll. All four are fixed with tests, and
  a crash now restarts in about 5 ms instead of 51.
- **A gap in the package draft.** Writing our codelab, we found that if the
  first upload of a version is tampered, the draft's rules let it block the
  genuine package forever. We fixed it by binding identity to an authentic
  copy, wrote it up for upstream (finding F9) and sent the fix to Eclipse
  S-CORE as ai_platform#34.

## Accomplishments that we're proud of

- A safety model and an LLM sharing one service with zero deadline misses,
  and a design where the LLM cannot take the CPU no matter what it is asked.
- Eleven concrete findings for the S-CORE package draft, each implemented
  and tested (docs/UPSTREAM.md): nine posted, two written up as proposals
  (timing admission, the operating-domain monitor). Fixes for three of them
  are open upstream as ai_platform#34.
- Turning the monitor on in our own drive scenario found a real problem we
  had not seen: 42% of the frames were below the trained speeds, and at 23 s
  the car crawled towards a pedestrian on an untrained CLEAR. The drive now
  holds there, and the end-to-end test checks it. Then we closed the gap the
  way a car maker would: perception 1.1.0, trained down to standstill,
  misses 8.5% of brakes at creeping speeds instead of 28%, and ships as a
  signed package with a rollback.
- A codelab that takes a developer from a model file to a signed, deadline-
  bound, access-controlled service that says what its model was trained on,
  in about 62 minutes. CI runs every command in it exactly as written and
  checks every output it shows; it is submitted to QNX's official codelabs
  (qnx/codelabs#146).

## What we learned

QNX message passing is not just IPC: priority inheritance, unblock pulses and
deferred replies together give you a scheduling and cancellation model for
free that a Linux service has to fake with sockets and timers. Our Linux
build, with the same code, shows exactly where faking it falls short: the
latency tail moves from run to run.

## What's next

Road-geometry attributes for the operating-domain monitor (the tunnel gap),
ONNX Runtime built from QNX's port and run on the target, the no-new-code
lockdown (`-X`) on by default once the QNX run shows it serving, a tested
policy-enabled image, and posting our last two package findings (F10, F11)
next to the nine already on the S-CORE draft (docs/ROADMAP.md).

## Built with

C, QNX SDP 8.0 (qcc), QEMU, ONNX Runtime (C API), Python (training and
packaging: PyTorch, ONNX, cryptography), Monocypher, jsmn, GitHub Actions.

## Build and run instructions

- **QNX version:** QNX SDP 8.0 (QNX OS 8.0).
- **Target:** QEMU x86_64 image from `mkqnximage --type=qemu --arch=x86_64`
  (KVM when the host has it, 2 vCPUs); `make TARGET=qnx ARCH=aarch64le`
  builds for ARM boards.
- **Toolchain:** `qcc -Vgcc_ntox86_64` from the SDP, GNU make.
- **One command:** `./twinlane qnx` checks the computer, makes the QNX
  image if missing, builds with `qcc`, boots QNX, starts the service and the
  drive, and opens the dashboard served by QNX at http://localhost:8080.
  `./twinlane test` runs every demo and benchmark into `results/qnx-<date>/`;
  `./twinlane install user@board` puts it on a QNX board over ssh.
- **Step by step:** `source ~/qnx800/qnxsdp-env.sh`, then `scripts/qnx_run.sh all`.
  Details: docs/RUNBOOK_QNX.md.
- **Without QNX:** `./twinlane linux` (or `make && make test && scripts/linux_demo.sh web`).

## Evidence of QNX use

| What | Where |
|---|---|
| Resource manager, thread pool, devctl, deferred `MsgReplyv()`, unblock pulse with `MsgInfo()`, attribute unlock, `close_ocb` | `os/qnx/aip_server_qnx.c` (`main`, `qnx_devctl`, `do_invoke`, `qm_complete`, `qnx_unblock`, `qnx_close_ocb`) |
| `TimerTimeout()` deadlines, `devctlv()`, `shm_open(SHM_ANON)` + `shm_create_handle()` | `os/qnx/scoreai_transport_qnx.c` (`aipc_call`, `aipc_buf_alloc`, `aipc_buf_handoff`) |
| `SCHED_SPORADIC` QM workers, `trace_logi()` / `trace_logf()` user events, `sched_curpriority` | `os/qnx/aip_platform_qnx.c` (`aip_platform_start_qm_worker`, `aip_platform_trace`, `aip_platform_trace_str`, `aip_platform_cur_prio`) |
| The kernel's trace read back: client blocked time, preemptions, LLM CPU placement | `tools/kernel_trace.py`; capture in `scripts/guest/run_all.sh`; results in `results/qnx-*/kernel_trace.md` |
| Alive supervision: heartbeat in shared memory, kill and restart of a hung service | `core/aip_heartbeat.c`, `core/aip_supervise.c`; `demo_restart` (hang phase) |
| Death notice: `_NTO_CHF_COID_DISCONNECT` channel, `_PULSE_CODE_COIDDEATH` pulse | `demo/demo_death.c`; results in `results/qnx-*/death.txt` |
| Timing admission at activation (measured on the target) | `core/aip_core.c` (`admit`); results in `results/qnx-*/admission.txt` |
| Per-thread CPU time per request and per model | `core/aip_core.c` (`run_job`) |
| Asynchronous requests: `MsgRegisterEvent()` secure events, `MsgDeliverEvent()` with the ticket in an updateable pulse, `_NTO_CHF_FIXED_PRIORITY` channel | `os/qnx/aip_server_qnx.c` (`do_invoke_async`, `async_finish`, `do_collect`), `os/qnx/scoreai_transport_qnx.c`, `demo/demo_async.c`; `results/qnx-*/async.txt` |
| QM workers confined to one CPU with a runmask | `os/qnx/aip_platform_qnx.c` (`qm_trampoline`, `ThreadCtl(_NTO_TCTL_RUNMASK)`) |
| Crash recovery: supervisor, kernel clean-up of a dead resource manager (`ESRCH`/`EBADF`), client reconnect | `core/aip_supervise.c`, `client/scoreai.c`, `demo/demo_restart.c`; `results/qnx-*/restart.txt`, the drive's crash test |
| Safety lane: custom ability created by the service, checked per load against the kernel's record of the sender | `os/qnx/aip_server_qnx.c` (`safety_gate_init`: `procmgr_ability_create()`; `safety_allowed`: `ConnectClientInfoAble()`), `demo/demo_safety_gate.c` (`procmgr_ability_lookup()`, deny + lock in a child); `results/qnx-*/safety_gate.txt` |
| Lockdown: 30 abilities denied and locked for root and non-root after start-up | `os/qnx/aip_server_qnx.c` (`lockdown`: `procmgr_ability(... PROCMGR_AOP_DENY \| PROCMGR_AOP_LOCK ...)`); `scoreai status` "Lockdown" line |
| No new code after start-up (`-X`): `prot_exec` and `prot_write_and_exec` denied and locked | `os/qnx/aip_nocode_qnx.c`; status file `code:` line; `nocode.txt` from the QNX run |
| Black box in `/dev/shmem` that survives the crash, read by the next instance | `core/aip_blackbox.c`, `include/aip_blackbox.h`, `core/aip_supervise.c`; `results/qnx-*/status_restarted.txt`, `blackbox_live.txt`, `scoreai-postmortem-*.txt` |
| The LLM's budget under priority-5 hogs on every CPU | `demo/demo_budget.c`; `results/qnx-*/budget.txt` |
| `/dev/score/status` read handler (`iofunc_read_verify`, `MsgReply`), slog2 logging | `os/qnx/aip_server_qnx.c` (`status_read`, `render_status`, `slog_init`) |
| libsecpol permissions on `_msg_info` | `os/qnx/aip_access_qnx.c`, `policy/scoreai.policy` |
| QNX build and QEMU run | `Makefile` (`TARGET=qnx`), `scripts/qnx_run.sh`, `scripts/guest/run_all.sh` |
| Output from QNX | `results/qnx-*/`: qcc build log, `scoreai status` (`os qnx`, `SCHED_SPORADIC`), `cat /dev/score/status` (`PRIO`/`FROM`), `priority.txt` (requests at 10 and 30 run at their clients' priorities), `budget.txt`, `pidin` thread snapshots, every demo, the drive trace and its host-side check |
| Demo on QNX | the video; `scripts/qnx_run.sh live` |

## Links

- Repository: https://github.com/DhairyaPatel-Devloper/score-aip-qnx
- Codelab: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/CODELAB.md
- Our review on the S-CORE package draft: https://github.com/eclipse-score/ai_platform/pull/19#issuecomment-7667372559
- Our fixes for the S-CORE package draft: https://github.com/eclipse-score/ai_platform/pull/34
- The codelab, submitted to QNX's official codelabs: https://github.com/qnx/codelabs/pull/146
- Video: (YouTube link)
- Docs site, with the recorded QNX drive replayed in the browser: https://twinlane.dualmindlab.tech
- The drive demo: https://twinlane.dualmindlab.tech/demo
