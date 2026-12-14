# For judges (/docs/guides/judges)

Twinlane (the code is score-aip) in one sentence: one QNX OS 8.0 service runs a car's safety AI and
its language-model co-pilot side by side. The safety model answers at its
caller's priority within a deadline the kernel enforces, the co-pilot gets a
CPU allowance, and every model is a signed package that can be rolled back.

The four criteria carry equal weight, so this page gives each one the same
treatment: what we claim, where the code is, and where you can see it work.
Every number here has a file behind it.

## Five minutes [#five-minutes]

1. **Watch it on QNX:** the video (link in [DEVPOST.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/DEVPOST.md#links)),
   or replay the drive recorded on QNX in your browser at
   [twinlane.dualmindlab.tech/demo](https://twinlane.dualmindlab.tech/demo):
   jump to the brake, the forged update, the crash.
2. **See what QNX changed:** `results/qnx-20261214-1801/compare.md` puts the
   QNX run next to the Linux reference, line by line ([RESULTS.md](/docs/project/results-tables));
   the site draws every result against its limit
   ([twinlane.dualmindlab.tech/docs/results](https://twinlane.dualmindlab.tech/docs/results)).
3. **Check the QNX calls:** the table in
   [DEVPOST.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/DEVPOST.md#evidence-of-qnx-use) names each QNX feature, the
   function that uses it and the output that shows it.
4. **Run it** with one command: `./twinlane qnx` with the QNX SDP 8.0 (QNX
   in QEMU, the dashboard served by QNX), or `./twinlane linux` on any x86-64
   Linux machine in about two minutes, dashboard at http://localhost:8080.
5. **Read the limits:** [what is real, and what is
   not](/docs#what-is-real-and-what-is-not).

## Technological implementation: built for QNX OS 8.0, and using it [#technological-implementation-built-for-qnx-os-80-and-using-it]

| What QNX does here | Code | Where it shows |
|---|---|---|
| The model service is a resource manager, `/dev/score/aip`; requests arrive as devctl messages with deferred replies (`MsgReplyv()`), so a long LLM run never holds a service thread | `os/qnx/aip_server_qnx.c` (`qnx_devctl`, `do_invoke`, `qm_complete`) | `status.txt` and `status_file.txt` in `results/qnx-<date>/` |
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
| A new version proves itself in shadow before it drives | A copy of each request the active version answers, taken after it answered, runs on the candidate on a QM worker and is compared class by class; a deployment rule refuses activation before N compared frames. In the reference drive: 1,850 scans, 87.6% agreement, 0 dropped (`scoreai pkg shadow`) |
| A model too slow for this computer is refused at activation | A signature says who built a model, not whether it fits the ECU; activation times it here and refuses it over the integrator's budget (`admit` in `core/aip_core.c`) |
| The model says when an input is outside its training | A signed monitor in the package checks every input; turned on in our own drive, it caught the car creeping at a pedestrian on an untrained CLEAR ([RESULTS.md](/docs/project/results-tables)) |
| A runtime that allocates is kept out of the safety lane | ONNX Runtime allocates while it runs; the service refuses it there at activation and at load, and runs it on one thread in the QM allowance |
| An attacker brings no code | `-X` gives up `prot_exec` after start-up; a hijacked service cannot load a library or make memory executable |
| A flight recorder that outlives the crash | The black box lives in shared memory; the next instance reports who died, how, and which request was in flight |

## What it is not [#what-it-is-not]

The models are small (16,964 and 449,760 parameters) and trained here on
synthetic data: they put real compute under real deadlines, and they are not
a driving product. QNX runs in QEMU on x86-64, not on a board. Nothing here
is certified. The example security policy has not run on a policy-enabled
image, and ONNX Runtime runs on Linux only until QNX's port is built. The
full list: [README.md](/docs#what-is-real-and-what-is-not).

---

*From [docs/JUDGES.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/JUDGES.md) in the repository.*