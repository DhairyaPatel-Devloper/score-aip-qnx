# Devpost submission

Paste-ready text for the Devpost form. Category: **Automotive & Mobility**.
Everything between **Paste from here** and **Paste to here** goes in the
"About the project" box. Its main headings are exactly Devpost's own sections
(Inspiration, What it does, How we built it, Challenges we ran into,
Accomplishments that we're proud of, What we learned, What's next); every
other point is a sub-point under one of them. It explains before it claims,
keeps the honest labels, and shows the key moments as short looping GIFs cut
from the film's scenes (`docs/gifs/`, made by `video/film/make_gifs.py`). Every
number comes from the QNX run committed in
[`results/qnx-20261214-2025`](../results/qnx-20261214-2025/).

## Project name

Twinlane

## Tagline (max 60 characters)

The brake never waits: two AIs, one QNX computer.

## Elevator pitch (max 200 characters)

One QNX OS 8.0 service runs a car's brake AI and its LLM co-pilot side by side. The brake is served at its own priority, the co-pilot gets a CPU budget, and only signed models run.

## Thumbnail

`docs/brand/twinlane-thumb.png` (1200 x 800). The logo and the social card
are in `docs/brand/` (`docs/BRAND.md`).

## Gallery

Upload `docs/gallery/01-the-moment.png` to `15-try-it.png`, in order, with
these captions. The first five tell the story; the rest are the details.

1. The brake never waits: the first emergency brake of the drive on QNX OS 8.0, at 61 km/h, with the co-pilot using 99% of its CPU.
2. The problem: on an ordinary operating system the brake decision waits behind the LLM.
3. Twinlane: a safety AI and an LLM co-pilot on one QNX OS 8.0 computer, each in its own lane.
4. Proof it runs on QNX OS 8.0: lines from the run's own files, from `uname -a` to the priority each request ran at.
5. How to read the live dashboard, served by QNX from the target.
6. QNX's own record: the kernel trace shows 0 of 100 brake requests preempted.
7. 2,098 brake answers in the 42 s drive on QNX OS 8.0, none late against the 10 ms deadline.
8. When things go wrong: the software crashes or a forged model arrives, and the brake keeps going.
9. The faults injected in the drive, and how fast each was handled.
10. Why QNX: the kernel mechanisms Twinlane is built on, each with what it measured.
11. The same code on Linux and on QNX: what the operating system adds.
12. How it works: one QNX service, two lanes, every QNX API labelled.
13. Every model update is signed, timed on this computer, shadowed and reversible.
14. Every result of the QNX run on one chart, each against its limit.
15. Try it in one command.

## Video

YouTube, public, under 3 minutes: https://youtu.be/187-FnjKTq4 The storyboard with every number
and its source is [`docs/VIDEO_SCRIPT.md`](VIDEO_SCRIPT.md).

---

**Paste from here**

![61 km/h, a person 31 m ahead: 1.8 seconds. A 3D render of the moment from our drive on QNX OS 8.0](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/01-the-moment.gif)

**In numbers, from our run on QNX OS 8.0:** 26 of 26 steps pass · 0 of 2,098 brake answers late · served at priority 30 (same code on Linux: 0) · the co-pilot held to 20% of a CPU beside a CPU hog (Linux: 8%) · 0 of 100 brake requests preempted in the QNX kernel's own trace · back 49 ms after a crash.

**See it without installing anything:** [twinlane.dualmindlab.tech](https://twinlane.dualmindlab.tech) replays the drive recorded on QNX in the real dashboard, with the docs and every result. The film: [youtu.be/187-FnjKTq4](https://youtu.be/187-FnjKTq4).

## Inspiration

![On an ordinary operating system, the brake request waits behind the co-pilot's chatter and arrives late (illustration)](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/02-the-problem.gif)

- **The problem, in one line:** a car's brake AI and its chatty AI co-pilot now share one computer, and on an ordinary operating system the brake can end up waiting.
- **One moment from our drive on QNX OS 8.0:**
  - The car is doing 61 km/h when a pedestrian steps out 31 m ahead. That leaves 1.8 seconds.
  - In the same instant the AI co-pilot is mid-sentence: two apps are asking it questions, and it is using 99% of its CPU.
  - The computer has to answer the brake first, every time, in under 10 ms.
- **Why an ordinary operating system lets the brake wait:**
  - Nothing in the request says which one matters more.
  - The service that runs the models picks up the brake request at its own priority, so the brake waits in line behind the chatter.
  - A late answer is as bad as a wrong one.
- **What the research told us:**
  - **Cars are folding many computers into a few.** Some premium cars carry 150 or more electronic control units, and new architectures move their functions onto a few central computers ([McKinsey](https://mckinsey.com/industries/semiconductors/our-insights/getting-ready-for-next-generation-ee-architecture-with-zonal-compute)).
    - So a brake model and a language model will share a CPU, and only the operating system can keep the slow one from delaying the urgent one.
  - **QNX already runs in those cars:** more than 275 million vehicles ([QNX, December 2025](https://www.accessnewswire.com/newsroom/en/electronics-and-engineering/qnx-embedded-technology-now-powering-more-than-275-million-vehicles-on-1117036)).
    - So we built on what cars already run, with nothing but what QNX OS 8.0 ships.
  - **A model update is a regulated software update.** UN Regulation No. 156 asks that updates be authentic and intact, and that a failed over-the-air update can be undone ([EUR-Lex](https://eur-lex.europa.eu/eli/reg/2021/388/oj)).
    - So every model is a signed package, and a bad one rolls back to the last approved version.
  - **AI safety now has an automotive standard.** ISO/PAS 8800 (December 2024) covers AI elements in road vehicles, including what they get wrong ([ISO](https://www.iso.org/standard/83303.html)).
    - So a model is timed on this computer before it may drive, and it says when an input is unlike its training.
  - **The industry's open core stack asked for this piece.** Eclipse S-CORE's AI Platform feature request describes model execution and lifecycle and names QNX as a priority-1 target, but the upstream repository holds template code only ([S-CORE](https://eclipse-score.github.io/score/main/features/ai_platform/)).
    - So we built that piece on QNX, and sent what we found back upstream.
- **Who it's for:**
  - **The carmaker or supplier** putting AI on a central computer: one service runs every model, and the integrator decides which lane each model gets.
  - **The safety engineer:** the brake model's deadline is enforced by the kernel and measured; the co-pilot is bounded, not trusted.
  - **The app developer:** one small C library, `libscoreai`, the same on QNX and on Linux.
  - **The person in the car:** the brake is on time; the co-pilot is a welcome extra.
  - **Not:** a certified safety product. The car and its sensor are simulated, and the models are small ones we trained for the demo.
- **Our goal:**
  - **The brake never waits** behind the co-pilot, whatever the co-pilot is asked.
  - **The co-pilot gets a fixed share** of the computer, and never more.
  - **Only signed, timed, proven models drive**, and a bad update can be undone.
  - **A crash or a hang of the AI service costs milliseconds**, not the brake.
  - **Every claim is measured on QNX OS 8.0**, with the files in the repository.

## What it does

![Twinlane: a brake AI and an AI co-pilot, each in its own lane, on one QNX computer](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/03-two-lanes.gif)

- **Twinlane is one QNX service that runs every AI model in the car, each in its own lane.**
  - Apps call it through `libscoreai`.
  - On QNX, each request is a message to a resource manager at `/dev/score/aip`.
- **Two lanes:**

  ![How Twinlane works: no queue for the brake, a fixed CPU budget for the co-pilot](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/04-how-it-works.gif)

  - **The safety lane** (the brake model):
    - No queue: the request is served at once, in the thread that received it.
    - QNX runs that thread at the priority of the app that asked, so the brake at priority 30 is served at 30.
    - The service reads its own priority while it serves and prints it, so anyone can check: `cat /dev/score/status` shows `PRIO 30` next to `FROM 30`.
    - Each request carries a kernel timeout (`TimerTimeout()`). When it fires, QNX tells the service with an unblock pulse, and the model stops at its next step with a clean reply.
  - **The co-pilot lane** (the language model):
    - Requests queue by priority, then deadline, and run on worker threads with a QNX sporadic budget: 20 ms of CPU in every 100 ms at priority 10, then background priority, on CPU 1 only.
    - The budget is a guarantee and a cap at once.
    - Replies are deferred (`_RESMGR_NOREPLY`, later `MsgReplyv()`), so a long answer never holds a service thread, and an app can get each answer as a QNX pulse instead of waiting.
- **Proven on QNX OS 8.0:**

  ![Our drive on real QNX OS 8.0: 2,098 brake answers, 0 late, then the crash test and the 49 ms restart, drawn from the run's own trace](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/05-the-drive.gif)

  - Built with `qcc` from QNX SDP 8.0 and run on QNX OS 8.0 in QEMU (x86-64, 2 vCPUs, KVM) by one command, `./twinlane test`: 26 of 26 steps pass, and 21 of 21 checks on the recorded drive.
  - In a 42 s drive with two apps loading the co-pilot, 2,098 brake answers came back and none was late against the 10 ms deadline (p99 0.771 ms, worst 2.201 ms).
  - Every one was served at its client's priority, 30.
  - Beside a priority-5 CPU hog on every core, the co-pilot kept its 20% (on Linux: 8%).
  - The QNX kernel's own trace shows 0 of 100 brake requests preempted.
- **When things break:**

  ![The real dashboard replaying the QNX drive: the AI service is killed, and the brake is back in 49 ms](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/06-crash.gif)

  - **A crash.** We kill the AI service with SIGKILL 38 s into the drive.
    - QNX removes the dead server's pathname and fails its pending messages at once.
    - A supervisor (`score-aip -W`) starts a new one, and each app's library reconnects and reloads its verified models on its next call.
    - In the gap, calls fail fast, so the car runs its fail-safe instead of waiting.
    - On QNX the brake answered again after 49 ms, 2 frames ran the fail-safe, and nothing collided.
  - **A hang.** A frozen service is worse than a dead one: on QNX its clients stay blocked past their deadlines while the kernel waits for it.
    - The service beats every 50 ms into shared memory the supervisor watches; after 500 ms without a beat, the supervisor kills it and starts a new one, which releases every client.
    - On QNX: answering again after 473 ms.
  - **The loop knows at once.** A QNX channel created with `_NTO_CHF_COID_DISCONNECT` gets a `_PULSE_CODE_COIDDEATH` pulse the moment the service's channel is destroyed: 0.171 ms on QNX, before the next 20 ms frame is due.
  - **A black box.** The service records every request in a lock-free ring in shared memory that outlives it. The next instance reads it and says what was running: "killed by signal 9; in flight: planner".
- **Only signed, proven models drive:**
  - **Signed packages** in the S-CORE draft format: an Ed25519 signature over the manifest, a SHA-256 for every file, an AI bill of materials, staged install, atomic activation, an approved last-known-good, and rollback with a signed floor.
    - Forged, edited, or signed by a stranger: refused before anything runs.
  - **Timed on this computer.** A signature says who made a model, not whether it fits this computer.
    - Activation runs the new version here first and refuses it if its p99 is over the integrator's budget.
    - An 8.5-million-parameter network was refused on QNX at a p99 of 6.5 ms against a 2 ms budget, and the active version stayed.
  - **Proven in shadow.** A new version gets a copy of every request the active one answers, runs on a co-pilot worker, and never answers; the service compares the classes they pick.
    - In the QNX drive, perception 1.1.0 was compared on 1,851 scans beside 1.0.0, agreed on 87.6%, and dropped none.
  - **Knows its limits.** A package can carry what its model was trained on: the range of every input and a small novelty network.
    - Every answer says inside or outside, and why: `ego_speed 38.62 m/s above the trained 35.08`, where the model had just called an obstacle that needs BRAKE "clear".
    - Out-of-range speeds are caught every time, with 0.1% false alarms.
- **Who may touch the brake:**
  - **Least privilege per operation.** `load`, `invoke`, `lifecycle` and `admin` are permissions of a custom secpol class, checked against what the kernel reports about each message's sender.
  - **Only trusted apps get the safety lane.** The service creates its own QNX ability, `scoreai/safety` (`procmgr_ability_create()`), and asks the kernel on every safety-model load whether the sender holds it (`ConnectClientInfoAble()`).
    - An infotainment app without it is refused the brake model, still gets the co-pilot, and cannot take the ability back once its launcher locked it out.
  - **A hijacked service can do little.** Once running, the service denies and locks 30 abilities it never needs again (spawn, fork, physical memory, I/O, interrupts, new paths, setuid). Not even root can give them back.
    - With `-X` it also gives up making memory executable: 32 abilities, and no new code.
- **See it, and try it:**
  - **How to read the dashboard:**
    - Top left: the car, the pedestrian, and the beams of the sensor that hit something. The big word is the decision: CLEAR, CAUTION or BRAKE.
    - Safety lane: every brake answer against its 10 ms deadline, and the priority it ran at.
    - Co-pilot lane: the language model's latest advice, and its CPU budget.
    - Models: which signed versions run, and the new one in shadow. Decisions: every refusal, upgrade, rollback and fault as it happens.
    - The dashboard is served by the QNX target itself; the drive recorded on QNX replays at [twinlane.dualmindlab.tech/demo](https://twinlane.dualmindlab.tech/demo).
  - **Try it with one command:** `./twinlane qnx` checks the computer, makes the QNX image if it is missing, builds with `qcc`, boots QNX OS 8.0 in QEMU, starts the service and the drive, and opens the dashboard.
    - No QNX? `./twinlane linux` runs the same code on Linux.
    - A QNX board? `./twinlane install user@board`.

## How we built it

![Real output of our QNX run: QNX OS 8.0, built with qcc, one command, 26 of 26 steps](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/07-on-qnx.gif)

- **C on QNX's own APIs:**
  - A resource manager with a thread pool, `devctlv()`, `TimerTimeout()`, unblock pulses and deferred `MsgReplyv()`.
  - `SCHED_SPORADIC` with a runmask, and `MsgRegisterEvent()`/`MsgDeliverEvent()` pulses.
  - libsecpol, custom abilities, `shm_create_handle()`, `trace_logi()` and slog2.
  - A second pathname (`/dev/score/status`) whose read handler renders live state.
  - Per-thread CPU clocks (`CLOCK_THREAD_CPUTIME_ID`, QNX 8.0's recommended companion to sporadic scheduling now that adaptive partitioning is gone) and `sched_curpriority` to prove inheritance.
- **Real models, trained by us:**
  - A perception network (16,964 parameters, 0.92 accuracy, 0.99 fault recall) on synthetic range scans.
  - A 449,760-parameter language model as the co-pilot, small on purpose so the whole demo runs in a QNX virtual machine. The service treats it as it would a large one: token by token, stoppable at a deadline, on a CPU allowance.
  - Our C runtimes reproduce PyTorch's output exactly on 40 golden prompts and allocate nothing per request.
- **ONNX Runtime for co-pilot models:**
  - An adapter for any ONNX Runtime from 1.14 on, opened before the service gives up its privileges, run on one thread inside the budget, and stopped at the client's deadline.
  - Refused in the safety lane, because it allocates while it runs.
  - Against the real ONNX Runtime 1.29.1 it picks the same class as our network for 64 of 64 test vectors.
- **The S-CORE package draft** (ai_platform PR #19): manifest, aggregate hash, register, verify, activate, rollback, load, its error codes and its JSON schema are in our tests.
- **One core, two transports:** the same core and API on Linux (a UNIX socket) for development and CI, so the QNX build's differences can be measured.
- **The kernel checks our numbers:** the service writes each request's client, start, end and deadline unblocks into the QNX kernel trace, and `tools/kernel_trace.py` reads a 2 s `tracelogger` capture back from kernel timestamps alone.
- **Verification:**
  - 595 unit checks and end-to-end tests of every demo.
  - 100,000 hostile inputs under AddressSanitizer and UBSan, ThreadSanitizer, and a fuzzer for both transports.
  - The codelab run in CI exactly as written, and a compile check of every QNX source against a stub sysroot written from the QNX 8.0 docs, all in GitHub Actions.
  - An audit (docs/AUDIT.md) added gcc's and clang's analysers and cppcheck.
- **Why QNX, and not Linux:** we run the same code on both, measured the same way. Linux is faster here in raw speed (it ran natively, QNX in a virtual machine), and both kept every deadline. What QNX adds is the guarantees:

  ![The same code on Linux and on QNX OS 8.0: the brake request served at priority 0 on Linux, at 30 on QNX](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/08-priority.gif)

  - **The priority the brake request ran at,** for a client at 30: **30 on QNX** (the message carries it) · 0 on Linux (a socket can't).

  ![Beside a CPU hog on every core: the co-pilot kept 20% on QNX, 8% on Linux](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/09-budget.gif)

  - **The co-pilot's CPU beside a CPU hog on every core:** **20% on QNX** (its sporadic budget) · 8% on Linux (starved).
  - **Told the service died:** **0.171 ms on QNX** (a kernel pulse naming the connection) · 1.610 ms on Linux (`POLLHUP`).
  - **Who may open the brake model:** an ability **the kernel** checks on QNX · a group rule on Linux.

  ![The QNX kernel's own trace: 0 of 100 brake requests preempted](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/10-kernel-trace.gif)

  - **An independent record of who ran when:** the **QNX kernel trace**, 0 of 100 brake requests preempted · none on Linux.

## Challenges we ran into

- **Deferred replies and reused receive IDs.**
  - QNX gives a client thread the same `rcvid` for its next request. If anything but the job's own thread replied (for example the default unblock handler's `EINTR`), the next request could get the previous one's answer.
  - We wrote down two rules and built the server around them (docs/ARCHITECTURE.md).
- **One slow client serialising everyone.**
  - The resource-manager layer locks the device's attribute structure around each handler.
  - Inference must run with it released.
- **Monitoring what the model was not trained on, honestly.**
  - Out-of-range speeds are easy; tunnel walls are not. Every value of a tunnel scan stays inside its trained range, and the five detectors we tried caught at most 6.6% of them while the model is wrong on 62%.
  - We ship what works, publish the miss, and name the fix: an explicit road-geometry attribute.
- **Running our own codelab exactly as written.**
  - Once CI ran every command of the codelab in one shell, as a reader pasting them would, it found four bugs in crash handling.
  - All four are fixed with tests, and a crash now restarts in about 5 ms on Linux instead of 51.
- **A gap in the package draft.**
  - If the first upload of a version is tampered, the draft's rules let it block the genuine package forever.
  - We fixed it by binding identity to an authentic copy, and sent the fix to Eclipse S-CORE as ai_platform#34.

## Accomplishments that we're proud of

![Back on that street: the car brakes and stops 10.5 m short (3D render, an illustration of the moment)](https://raw.githubusercontent.com/DhairyaPatel-Devloper/score-aip-qnx/main/docs/gifs/11-stopped-in-time.gif)

- **A complete system, not a demo:** the service, the client library, the dashboard served by QNX, the signed packages, the supervisor, the docs site and one command to run it all, measured on QNX OS 8.0.
- **Zero late brake answers** with a brake model and a language model sharing one QNX service, and a design where the co-pilot cannot take the CPU, whatever it is asked.
- **Our own monitor found a real problem, and we closed it:**
  - Turning the domain monitor on in our drive showed that at 23 s the car crawled towards a pedestrian on an answer from outside the model's training. The car now holds there, and the end-to-end test checks it.
  - Then we closed the gap the way a carmaker would: perception 1.1.0, trained down to standstill, misses 8.5% of brakes at creeping speeds instead of 28%, and ships as a signed package with a rollback.
- **Twelve findings for the S-CORE package draft,** each implemented and tested (docs/UPSTREAM.md): nine posted, three written up as proposals. Fixes for three are open upstream as ai_platform#34.
- **A codelab** that takes a developer from a model file to a signed, deadline-bound, access-controlled service in 17 steps, about 62 minutes. CI runs every command in it as written and checks every output; it is submitted to QNX's official codelabs as qnx/codelabs#146.
- **How this entry meets the criteria:**
  - **Technological implementation.** Built for and run on QNX OS 8.0: a resource manager, message-driven priority inheritance, kernel deadlines, sporadic scheduling, pulses, custom abilities, secpol, kernel-cleaned crash recovery and the kernel trace. 26 of 26 steps pass on QNX.
  - **Design.** A complete product: one command to run it, a live dashboard served by QNX, a docs site with the recorded drive, signed packages with a full lifecycle, and recovery from crashes and hangs.
  - **Potential impact.** Cars are moving AI onto shared central computers, and QNX already runs in more than 275 million vehicles. A brake that never waits behind a co-pilot, and updates that cannot hurt the car, are what that move needs.
  - **Innovation and AI creativity.** Two very different AIs on one QNX service, with the kernel itself (not a scheduler we wrote) keeping them apart; models that are timed on the target, proven in shadow, and say when an input is unlike their training.
  - **Best use of QNX-specific technologies.** Native message passing and resource managers (the whole service), real-time services (kernel deadlines, sporadic scheduling, priority inheritance), microkernel architecture (the kernel cleans up a dead server at once, so the AI service can crash without taking the brake), and security policies (secpol, a custom ability, the lockdown).
  - **Best codelab.** 17 steps, every output checked in CI, submitted to QNX's codelabs: qnx/codelabs#146.

## What we learned

- **QNX message passing is more than IPC.** Priority inheritance, unblock pulses and deferred replies together give a service a scheduling and cancellation model for free.
- **On Linux, a service has to fake that** with sockets and timers.
- **Our Linux build, the same code, shows exactly where faking it falls short:** the priority a request runs at, and the share a greedy model takes.

## What's next for Twinlane

- **A Raspberry Pi 5 running QNX OS 8.0:** the same binaries, built with `make TARGET=qnx ARCH=aarch64le`, installed with `./twinlane install`.
- **The service started at boot,** in the QNX image's own start-up, instead of from a shell.
- **The road-geometry attribute** for the domain monitor (the tunnel gap), and ONNX Runtime built from QNX's port, on the target.
- **The no-new-code lockdown (`-X`) on by default,** and our last three package findings (F10 to F12) posted upstream.

**Paste to here**

## Built with

C, QNX SDP 8.0 (qcc), QEMU, ONNX Runtime (C API), Python (training and
packaging: PyTorch, ONNX, cryptography), Monocypher, jsmn, Next.js and
Fumadocs (the docs site), GitHub Actions.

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

Each QNX feature, the code that uses it, and the output that shows it in
`results/qnx-20261214-2025/`.

| QNX feature | Code (file: functions) | Output from the QNX run |
|---|---|---|
| Resource manager, thread pool, devctl, deferred `MsgReplyv()`, unblock pulse with `MsgInfo()`, attribute unlock, `close_ocb` | `os/qnx/aip_server_qnx.c`: `main`, `qnx_devctl`, `do_invoke`, `qm_complete`, `qnx_unblock`, `qnx_close_ocb` | `status.txt`, `status_live.txt` |
| Message-driven priority inheritance, read back with `sched_curpriority` | `os/qnx/aip_platform_qnx.c`: `aip_platform_cur_prio`; `core/aip_core.c`: `run_job` | `status_live.txt` (`PRIO 30`, `FROM 30`), `priority.txt` (30 for 30, 10 for 10) |
| `TimerTimeout()` deadlines, `devctlv()`, `shm_open(SHM_ANON)` + `shm_create_handle()` | `os/qnx/scoreai_transport_qnx.c`: `aipc_call`, `aipc_buf_alloc`, `aipc_buf_handoff` | `deadline.txt`, `shm.txt` |
| `SCHED_SPORADIC` co-pilot workers, a runmask on one CPU | `os/qnx/aip_platform_qnx.c`: `aip_platform_start_qm_worker`, `qm_trampoline` (`ThreadCtl(_NTO_TCTL_RUNMASK)`) | `budget.txt` (20% beside the hogs), `pidin_threads.txt` |
| Asynchronous answers: `MsgRegisterEvent()` secure events, `MsgDeliverEvent()` with the ticket in an updateable pulse, `_NTO_CHF_FIXED_PRIORITY` | `os/qnx/aip_server_qnx.c`: `do_invoke_async`, `async_finish`, `do_collect`; `demo/demo_async.c` | `async.txt` (268 answers as pulses, 0 misses) |
| Kernel trace: `trace_logi()`/`trace_logf()` user events, read back from `tracelogger` | `os/qnx/aip_platform_qnx.c`: `aip_platform_trace`; `tools/kernel_trace.py` | `kernel_trace.md`, `kernel_trace.svg`, `score-aip.kev` (0 of 100 preempted) |
| Crash recovery: kernel clean-up of a dead resource manager (`ESRCH`/`EBADF`), supervisor, client reconnect | `core/aip_supervise.c`, `client/scoreai.c`, `demo/demo_restart.c` | `restart.txt`, `status_restarted.txt`, the drive's crash test |
| Death notice: `_NTO_CHF_COID_DISCONNECT`, `_PULSE_CODE_COIDDEATH` | `demo/demo_death.c` | `death.txt` (0.171 ms) |
| Alive supervision: heartbeat in shared memory | `core/aip_heartbeat.c`, `core/aip_supervise.c` | `restart.txt` (hang phase), `status_restarted.txt` |
| Black box in `/dev/shmem` that outlives the process | `core/aip_blackbox.c`, `include/aip_blackbox.h` | `blackbox_live.txt`, `scoreai-postmortem-*.txt` |
| Custom ability `scoreai/safety`, checked per load | `os/qnx/aip_server_qnx.c`: `safety_gate_init` (`procmgr_ability_create()`), `safety_allowed` (`ConnectClientInfoAble()`); `demo/demo_safety_gate.c` | `safety_gate.txt` |
| Lockdown: 30 abilities denied and locked after start-up | `os/qnx/aip_server_qnx.c`: `lockdown` (`procmgr_ability(... PROCMGR_AOP_DENY \| PROCMGR_AOP_LOCK ...)`) | `status.txt` (`Lockdown: 30 abilities`) |
| No new code after start-up (`-X`): `prot_exec`, `prot_write_and_exec` | `os/qnx/aip_nocode_qnx.c` | `nocode.txt` (32 abilities, `code:` line) |
| libsecpol permissions on `_msg_info` | `os/qnx/aip_access_qnx.c`, `policy/scoreai.policy` | `secpol.txt` |
| `/dev/score/status` read handler (`iofunc_read_verify`, `MsgReply`), slog2 logging | `os/qnx/aip_server_qnx.c`: `status_read`, `render_status`, `slog_init` | `status_file.txt`, `slog2.txt` |
| Timing admission, measured on the target | `core/aip_core.c`: `admit` | `admission.txt` |
| QNX build and QEMU run | `Makefile` (`TARGET=qnx`), `scripts/qnx_run.sh`, `scripts/guest/run_all.sh`, `./twinlane` | `build.log` (the qcc toolchain, `gcc_ntox86_64`), `file.txt` (every binary loads through QNX's `/usr/lib/ldqnx-64.so.2`), `target.txt` (`QNX noname 8.0.0 ... x86pc x86_64`), `summary.txt` (26 of 26) |
| Demo on QNX | `scripts/guest/live.sh`, `demo/demo_drive.c`, `demo/drive_http.h` | the video; `./twinlane qnx` |

## Try it out links

These go in the form's "Try it out" field, in this order:

1. https://twinlane.dualmindlab.tech/demo (the drive recorded on QNX, in the real dashboard)
2. https://twinlane.dualmindlab.tech (the docs)
3. https://github.com/DhairyaPatel-Devloper/score-aip-qnx (the code, results and codelab)

## Codelab URL

For the form's codelab field (the Best Codelab prize):
https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/CODELAB.md,
submitted to QNX's codelabs as https://github.com/qnx/codelabs/pull/146.

## Links

- Repository: https://github.com/DhairyaPatel-Devloper/score-aip-qnx
- Docs site, with the recorded QNX drive replayed in the browser: https://twinlane.dualmindlab.tech
- The drive demo: https://twinlane.dualmindlab.tech/demo
- How to explain Twinlane to someone who knows nothing: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/EXPLAIN.md
- Codelab: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/CODELAB.md
- The codelab, submitted to QNX's official codelabs: https://github.com/qnx/codelabs/pull/146
- Our review on the S-CORE package draft: https://github.com/eclipse-score/ai_platform/pull/19#issuecomment-7667372559
- Our fixes for the S-CORE package draft: https://github.com/eclipse-score/ai_platform/pull/34
- Video: https://youtu.be/187-FnjKTq4
