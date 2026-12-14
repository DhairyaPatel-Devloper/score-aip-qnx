# For judges (/docs/guides/judges)

Everything you need to judge Twinlane in a few minutes, with links to the
evidence. If you only have one minute, read the first section and open the
[drive demo](https://twinlane.dualmindlab.tech/demo).

## In one minute [#in-one-minute]

- **What it is:** one QNX OS 8.0 service that runs a car's brake AI and its
  LLM co-pilot side by side, each in its own lane. Its code is called
  score-aip.
- **The one moment:** in our drive on QNX, a pedestrian steps out 31 m
  ahead of a car doing 61 km/h, while the co-pilot is using 99% of its CPU.
  The brake answer still comes back on time. In the whole 42 s drive, 0 of
  2,098 brake answers were late against their 10 ms deadline.
- **Why QNX:** a QNX message carries its sender's priority, so the brake is
  served at the brake's priority, 30 (the same code on Linux: 0). The
  co-pilot runs under QNX sporadic scheduling, held to 20% of a CPU beside a
  CPU hog (Linux: 8%). The kernel's own trace shows 0 of 100 brake requests
  preempted.
- **Try it without installing anything:** the drive recorded on QNX replays
  in the real dashboard at
  [twinlane.dualmindlab.tech/demo](https://twinlane.dualmindlab.tech/demo).
  Jump to the brake, the forged update, the crash.
- **Honest status:** the service, the models and QNX are real; the car and
  its sensor are simulated; the numbers come from QNX OS 8.0 in QEMU on a
  laptop, not a car computer. A research prototype, not certified.

**The film (under 3 minutes):** link in [DEVPOST.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/DEVPOST.md#video).

**Reading the dashboard for the first time?** Top left is the road and the
decision; the safety lane shows every brake answer against its deadline and
the priority it ran at; the co-pilot lane shows the language model's advice
and its budget. The point-by-point guide: [EXPLAIN.md](/docs/guides/explain).

## Try it in two minutes [#try-it-in-two-minutes]

| Step | Where | What you'll see |
|---|---|---|
| 1 | [The drive demo](https://twinlane.dualmindlab.tech/demo) | The real dashboard replaying the 42 s drive recorded on QNX OS 8.0. Click a moment: the emergency brake at 2.5 s, three forged updates refused, a signed upgrade, a rollback, a blinded sensor, and at 38 s the whole AI service killed. Switch to the Linux run to compare |
| 2 | [Every result](https://twinlane.dualmindlab.tech/docs/results) | Each result of the QNX run as a bar against its limit, every step and drive check, and the raw files |
| 3 | [Why QNX](https://twinlane.dualmindlab.tech/docs/why-qnx) | The QNX features Twinlane is built on, each with what it measured, next to the same code on Linux |
| 4 | [The architecture](https://twinlane.dualmindlab.tech/docs/how-it-works/architecture) | One brake request, message by message, and every part with a diagram |
| 5 | `./twinlane qnx` (with the QNX SDP 8.0) | Builds with `qcc`, boots QNX OS 8.0 in QEMU, and opens the live dashboard served by QNX. No SDP: `./twinlane linux` runs the same code on Linux |

## Where each criterion is answered [#where-each-criterion-is-answered]

| Criterion | Evidence |
|---|---|
| **Technological implementation** | A resource manager with message-driven priority inheritance, kernel deadlines, sporadic scheduling, pulses, a custom ability, secpol and the kernel trace; each with its file, function and output in the [evidence table](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/DEVPOST.md#evidence-of-qnx-use). 26 of 26 steps pass on QNX OS 8.0 ([summary.txt](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/results/qnx-20261214-2025/summary.txt)) |
| **Design** | One command to run it; a live dashboard served by QNX; a [docs site](https://twinlane.dualmindlab.tech) with the recorded drive; signed packages with a full lifecycle; recovery from crashes and hangs; a codelab that CI runs as written ([below](#design-a-product-not-a-proof-of-concept)) |
| **Potential impact** | Cars are moving AI onto shared central computers, and QNX already runs in more than 275 million vehicles; UN R156 and ISO/PAS 8800 ask for exactly the update and AI safety mechanisms built here ([below](#potential-impact)) |
| **Innovation and AI creativity** | Two very different AIs kept apart by the QNX kernel itself; models timed on the target, proven in shadow, and able to say when an input is unlike their training ([below](#innovation-and-ai-creativity)) |
| **Best use of QNX-specific technologies** | Native message passing and resource managers (the whole service), real-time services (kernel deadlines, sporadic scheduling, priority inheritance), microkernel architecture (the kernel cleans up a dead server at once, so the AI can crash without taking the brake), security policies (secpol, a custom ability, a lockdown of 30 abilities) |
| **Best codelab** | [CODELAB.md](/docs/guides/codelab): 17 steps in about 62 minutes, every output checked in CI, submitted to QNX's codelabs as [qnx/codelabs #146](https://github.com/qnx/codelabs/pull/146) |

## Status, honestly [#status-honestly]

| Part | State |
|---|---|
| The service on QNX OS 8.0: lanes, deadlines, budget, recovery, packages, access | Built and measured on QNX OS 8.0 in QEMU with KVM: 26 of 26 steps, 21 of 21 drive checks ([results/qnx-20261214-2025](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/tree/main/results/qnx-20261214-2025)) |
| The same code on Linux | Built and tested on every push: 595 unit checks, end-to-end suites, sanitizers |
| The car and its sensor | **Simulated**: a 42 s scenario with a 64-beam range sensor |
| The models | Real but small, trained by us on synthetic data: a 16,964-parameter perception network and a 449,760-parameter language model |
| Physical hardware | Not tried: QNX ran in QEMU. `make TARGET=qnx ARCH=aarch64le` builds for a Raspberry Pi; `./twinlane install` puts it on a board over ssh |
| Certification | None. A research prototype |

## Technological implementation: built for QNX OS 8.0, and using it [#technological-implementation-built-for-qnx-os-80-and-using-it]

| What QNX does here | Code | Where it shows |
|---|---|---|
| The model service is a resource manager, `/dev/score/aip`; requests arrive as devctl messages with deferred replies (`MsgReplyv()`), so a long LLM run never holds a service thread | `os/qnx/aip_server_qnx.c` (`qnx_devctl`, `do_invoke`, `qm_complete`) | `status.txt` and `status_file.txt` in `results/qnx-20261214-2025/` |
| A safety request runs at its caller's priority: QNX passes the sender's priority to the receiving thread, and safety requests never queue | `do_invoke`; `aip_platform_cur_prio()` in `os/qnx/aip_platform_qnx.c` | `priority.txt`; `PRIO 30` / `FROM 30` in `status_file.txt`; the kernel trace's preemption count (`kernel_trace.md`) |
| A late answer is refused by the kernel: the client arms `TimerTimeout()`, the service gets an unblock pulse, stops the model at its next layer or token and still answers | `os/qnx/scoreai_transport_qnx.c` (`aipc_call`); `qnx_unblock` | `deadline.txt`; the drive's partial plans in `results.txt` |
| The LLM gets an allowance: QM workers run under `SCHED_SPORADIC`, confined to one CPU with a runmask | `aip_platform_start_qm_worker`, `qm_trampoline` | `budget.txt` (its CPU share alone, then with a priority-5 hog on every CPU) |
| Only trusted apps reach the safety lane: the service creates its own ability, `scoreai/safety`, and asks the kernel about the sender on every safety load | `safety_gate_init` (`procmgr_ability_create()`), `safety_allowed` (`ConnectClientInfoAble()`) | `safety_gate.txt` |
| A hijacked service can do little: 30 abilities denied and locked after start-up, 32 with `-X`, which also stops any new executable code | `lockdown`; `os/qnx/aip_nocode_qnx.c` | the `Lockdown` line in `status.txt`; `nocode.txt` |
| The safety loop learns of a dead service at once: `_NTO_CHF_COID_DISCONNECT` and `_PULSE_CODE_COIDDEATH` | `demo/demo_death.c` | `death.txt` |
| Async LLM answers as secure events: `MsgRegisterEvent()` / `MsgDeliverEvent()` | `do_invoke_async`, `async_finish`, `demo/demo_async.c` | `async.txt` |
| The kernel's own record: requests are marked in the kernel trace and read back from kernel timestamps alone | `aip_platform_trace`; `tools/kernel_trace.py` | `kernel_trace.md` and `kernel_trace.svg` |
| The live service as a file, logging through slog2 | `status_read`, `render_status`, `slog_init` | `cat /dev/score/status` in `status_file.txt` |

All of it: the [evidence table](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/DEVPOST.md#evidence-of-qnx-use). Every QNX
call our docs name, 32 of them, is in the code, and the rarest ones were
checked against their QNX 8.0 reference pages
([AUDIT.md](/docs/project/audit#prototype-check-against-the-qnx-80-documentation-13-december-060)).

**How we know it works.** 595 unit checks and end-to-end suites on every
push, also under AddressSanitizer + UBSan and ThreadSanitizer; the QNX code
compiled on every push against a stub sysroot written from the QNX 8.0
documentation; 100,000 hostile inputs sent to a real model through its
domain monitor with no sanitizer report; gcc, clang and cppcheck analysis
([AUDIT.md](/docs/project/audit)); the ONNX Runtime adapter checked against the real
ONNX Runtime 1.29.1 (`results/onnxruntime-20261214/`). Results:
[RESULTS.md](/docs/project/results-tables).

## Design: a product, not a proof of concept [#design-a-product-not-a-proof-of-concept]

| A user wants to | Command | What they get |
|---|---|---|
| Start the service, supervised | `score-aip -W` | back about 5 ms after a crash and about half a second after a hang, with a post-mortem from its black box |
| See it live | `cat /dev/score/status`, `scoreai status`, or the dashboard | every model, its priority, deadlines, CPU time, the lockdown, the last crash, and a shadow's comparison as it counts |
| Ship a model | `tools/aipkg.py build ... --key ...` | a signed package: Ed25519, SHA-256, an AI bill of materials, its trained domain |
| Install it | `scoreai pkg install <dir>` | registered, verified, timed on this computer, activated, or refused with the reason |
| Try a new version on real requests first | `scoreai pkg shadow <name> <version>` | it runs beside the active version on copies of its requests and never answers; `scoreai pkg shadow <name>` shows where they differ |
| Undo it | `scoreai pkg rollback <name>` | the last approved version, never one the floor or the timing check refused |
| Free space | `scoreai pkg remove <name> <version>` | refused for the active version and the rollback target |
| Learn it | [CODELAB.md](/docs/guides/codelab) | 17 steps in about 62 minutes; CI runs every command and checks every output |

Releases follow semantic versioning with a protocol handshake, a
[changelog](/docs/project/changelog) that says what each release improved and by how
much, and a [release process](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/RELEASING.md) rehearsed on every push. The
[runbook](/docs/guides/runbook-qnx) takes a new machine to the QNX results.

## Potential impact [#potential-impact]

- **The problem is the car's.** Some premium cars carry 150 or more
  electronic control units, and new architectures move their functions onto
  a few central computers
  ([McKinsey](https://mckinsey.com/industries/semiconductors/our-insights/getting-ready-for-next-generation-ee-architecture-with-zonal-compute)).
  A brake model and a language model then share one CPU, and only the
  operating system can keep the slow one from delaying the urgent one.
- **QNX is already in those cars:** more than 275 million vehicles
  ([QNX, December 2025](https://www.accessnewswire.com/newsroom/en/electronics-and-engineering/qnx-embedded-technology-now-powering-more-than-275-million-vehicles-on-1117036)).
  score-aip uses only what QNX OS 8.0 ships.
- **Model updates are regulated updates.** UN Regulation No. 156 asks a
  vehicle to protect the authenticity and integrity of software updates and,
  when an over-the-air update fails, to restore the previous version or
  reach a safe state ([EUR-Lex](https://eur-lex.europa.eu/eli/reg/2021/388/oj)).
  score-aip gives AI models both on the computer: signatures and hashes
  checked before activation, and a rollback to the last approved version.
  Compliance itself is the manufacturer's process; this is the mechanism.
- **AI safety has its first automotive standard,** ISO/PAS 8800 (December
  2024), on unsafe behaviour from AI elements in road vehicles, including
  their output insufficiencies ([ISO](https://www.iso.org/standard/83303.html)).
  The operating-domain monitor and the timing admission are mechanisms of
  that kind, argued in the [safety case](/docs/project/safety-case).
- **It is the open industry stack's missing piece.** Eclipse S-CORE's AI
  Platform feature request names QNX as its first target; its repository
  holds template code. score-aip maps onto the feature request
  ([SPEC_MAPPING.md](/docs/project/s-core-mapping)), and our review and fixes went
  upstream: [ai_platform #34](https://github.com/eclipse-score/ai_platform/pull/34)
  and the codelab in QNX's official format,
  [qnx/codelabs #146](https://github.com/qnx/codelabs/pull/146)
  ([UPSTREAM.md](/docs/project/upstream)).

## Innovation and AI creativity [#innovation-and-ai-creativity]

| Idea | Why it is not the obvious design |
|---|---|
| Serve safety inference at the caller's priority | Most model servers queue requests; on QNX the request carries its sender's priority into the server, so the brake model is never behind the LLM (`priority.txt`) |
| A deadline that stops the model, not just the wait | The kernel's unblock pulse reaches the model loop, which stops at the next layer or token and returns what it has: half an LLM plan instead of none (`qnx_unblock`) |
| A safety lane guarded by a custom QNX ability | The client sends no flag the service would have to trust; the kernel answers whether the sender holds `scoreai/safety` (`safety_allowed`) |
| A new version proves itself in shadow before it drives | A copy of each request the active version answers, taken after it answered, runs on the candidate on a QM worker and is compared class by class; a deployment rule refuses activation before N compared frames. In the QNX drive: 1,851 scans, 87.6% agreement, 0 dropped (`scoreai pkg shadow`) |
| A model too slow for this computer is refused at activation | A signature says who built a model, not whether it fits the ECU; activation times it here and refuses it over the integrator's budget (`admit` in `core/aip_core.c`) |
| The model says when an input is outside its training | A signed monitor in the package checks every input; turned on in our own drive, it caught the car creeping at a pedestrian on an untrained CLEAR ([RESULTS.md](/docs/project/results-tables)) |
| A runtime that allocates is kept out of the safety lane | ONNX Runtime allocates while it runs; the service refuses it there at activation and at load, and runs it on one thread in the QM allowance |
| An attacker brings no code | `-X` gives up `prot_exec` after start-up; a hijacked service cannot load a library or make memory executable |
| A flight recorder that outlives the crash | The black box lives in shared memory; the next instance reports who died, how, and which request was in flight |

## Questions you might have [#questions-you-might-have]

**Why is QNX slower than Linux in some rows?** QNX ran inside QEMU on a
laptop, with virtual timers; the Linux reference ran natively on a cloud
machine. Both kept every deadline. What the comparison shows is what each
kernel guarantees: the priority a request runs at (30 against 0), the
co-pilot's budget (20% against 8%), and the kernel's record (0 of 100
preempted).

**Why no Raspberry Pi?** The rules accept QEMU, and we put the time into
measuring what QNX guarantees. The code builds for a Pi
(`make TARGET=qnx ARCH=aarch64le`) and `./twinlane install user@board`
installs it over ssh; running it on a Pi 5 is the first item under
"What's next".

**Is the co-pilot a real language model?** Yes, a small one: 449,760
parameters, trained by us so the whole demo runs in a QNX virtual machine.
The service treats it as it would a large one: token by token, stoppable at
its deadline, on a CPU budget.

**What happens if the co-pilot is asked for everything at once?** Its
requests queue in its own lane and run on workers with a sporadic budget:
20 ms of CPU in every 100 ms at priority 10, then background priority, on
CPU 1. With a CPU hog on every core it still got 20%, and no more.

**What if the AI service itself crashes?** The QNX kernel removes the dead
server's pathname and fails its pending messages at once, a supervisor
starts a new one, and each app reconnects with its verified models. In the
drive the brake answered again after 49 ms, the car ran its fail-safe
meanwhile, and nothing collided.

## What it is not [#what-it-is-not]

The models are small (16,964 and 449,760 parameters) and trained here on
synthetic data: they put real compute under real deadlines, and they are not
a driving product. QNX runs in QEMU on x86-64, not on a board. Nothing here
is certified. The example security policy has not run on a policy-enabled
image, and ONNX Runtime runs on Linux only until QNX's port is built. The
full list: [README.md](/docs#what-is-real-and-what-is-not).

---

*From [docs/JUDGES.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/JUDGES.md) in the repository.*