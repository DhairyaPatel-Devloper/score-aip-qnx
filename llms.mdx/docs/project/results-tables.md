# Results tables (/docs/project/results-tables)

What has been measured, on what, and how to reproduce it. Raw output lives in
[`results/`](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/tree/main/results): `results/linux-20261213/` for the Linux reference,
[`results/qnx-20261214-2025/`](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/tree/main/results/qnx-20261214-2025) for the latest
QNX run (`scripts/qnx_run.sh all`).

## Correctness [#correctness]

| Check | Result | Where |
|---|---|---|
| Package store (register, verify, activate, approve, rollback, remove, every refusal, poisoning and repair, identity kept after a removal, an interrupted removal finished, the monitor shipped and verified) | 182 checks pass | `tests/test_pkg.c` |
| Service core (domains, quotas, cancellation, teardown, CPU clock, priority, black box, timing admission, the operating-domain monitor against its Python reference and inside the service, shadow mode and its activation rule) | 256 checks pass | `tests/test_core.c` |
| Runtimes (C planner equals PyTorch greedy output on 40 prompts; MLP within 1e-3; the ONNX Runtime adapter against a stand-in library: refusals at load, a dynamic batch dimension served as one, data path, one thread, stops before a run and in one; the warm-up at load) | 134 checks pass | `tests/test_backends.c`, `tests/fake_ort.c` |
| No new code after start-up (`-X`, Linux seccomp): once locked, mprotect and mmap with PROT_EXEC, a file mapped as code, dlopen and execve fail with EPERM, also from a thread started before the lock; ordinary memory works | 10 checks pass | `tests/test_nocode.c` |
| What `-X` costs a request (Linux seccomp; perception alone at 500 Hz, 2,500 requests a run, runs alternating without and with it) | p50 92 to 115 µs and p99 158 to 242 µs either way: below the run-to-run spread. On QNX abilities are checked when memory is mapped, never per request | `results/linux-20261213/nocode-0.6.11.txt` |
| Shipped manifests against the S-CORE schema | 8 packages valid | `tests/test_manifest_schema.py` |
| End to end: lifecycle, deadline, priority, shared memory, stress (SIGKILL), fuzz (1,500 rounds), mixed load, access control, the drive scenario with perception 1.1.0 in shadow, restarts after crashes, an orderly stop, shadow mode and its activation rule through the CLI | all pass | `tests/e2e_linux.sh` |
| End to end, ONNX Runtime adapter (stand-in library): install and answer, a run stopped at its client's 100 ms deadline (answer after 103 ms), refused in the safety domain at activation and at load, missing and too-old libraries refused while every other model runs; under `-X`, the filter in force (Seccomp 2), the runtime opened before it, requests and a new install still served; `demo_onnx` reports a runtime that answers differently, and a missing one | 19 of 19 | `tests/e2e_onnx.sh` |
| The ONNX Runtime adapter against the real ONNX Runtime 1.29.1 (Linux, GitHub's runner; the onnx-check workflow, run on request) | 11 of 11 (10 of 10 in the first run): 64 of 64 the same class as the built-in runtime, scores within 7.6e-06 of it and of the trainer's; a Loop asked for 2.5 billion passes (48 minutes at the 1.15 µs a pass measured on a run that finishes) stopped inside ONNX Runtime 104 ms after a 100 ms deadline; no thread of its own (2 threads without the library, with it, and after the runs); the same under `-X`. Round trip about the same as the built-in runtime: p50 49.1 against 51.1 µs in one run, 73.1 against 65.1 µs in the other | `tests/ort_real.sh`, `demo/demo_onnx.c`, `results/onnxruntime-20261214/` |
| The codelab, run as a reader runs it: every command block in one shell, every output it shows | 21 blocks run, 18 of 18 outputs as shown | `make codelab-check`, `results/linux-20261213/codelab-0.6.18.txt` |
| Hostile inputs to perception through its domain monitor, ASan + UBSan build | 100,000: every reply answered, refused, rejected or timed out; no sanitizer report | `demo/demo_fuzz.c`, `results/linux-20261213/fuzz-0.6.7.txt` |
| Links, anchors and repository paths named in the docs | 96 links and 434 paths, none broken | `tools/check_links.py` (in `make test`) |
| AddressSanitizer + UndefinedBehaviorSanitizer, ThreadSanitizer over all of the above | clean | `make sanitize`, `make tsan` |
| Every QNX source against the stub QNX 8.0 sysroot, with and without libsecpol | compiles, no warnings | `make qnx-check` |

All of it runs in GitHub Actions on every push (`.github/workflows/ci.yml`),
except the check against the real ONNX Runtime, which downloads the library
and runs only when asked (`.github/workflows/onnx-check.yml`).
ThreadSanitizer found two real races in the Linux server (a use-after-free
when a client disconnects at once, and a non-atomic shutdown flag) and one in
a demo; writing the codelab found a store-poisoning gap in package
registration. Running the codelab as written (0.6.3) found three more: the
supervisor held back a service that crashed soon after it began serving,
an orderly stop was reported as a crash, and long crash reports were cut
mid-word. All are fixed, with tests.

## Models [#models]

| Model | Parameters | Quality |
|---|---|---|
| Perception MLP, 65 → 128 → 64 → 4 | 16,964 | test accuracy 0.9215; BRAKE recall 0.8929; SENSOR_FAULT recall 0.9877 |
| Perception 1.1.0, same network, trained on 0 to 35 m/s | 16,964 | test accuracy 0.9226; BRAKE recall 0.8967; SENSOR_FAULT recall 0.9812 |
| Planner, tiny Llama (dim 96, 4 layers, 68 characters) | 449,760 | action accuracy 0.984 (1.0.0), 0.986 (1.1.0) |

Both are trained on synthetic data by `tools/train/`. They are small on
purpose: real compute with real deadlines on a CPU-only target, not driving
skill.

The perception package carries its operating-domain monitor (0.6.0): trained
bounds per input plus a 65-64-16-64-65 autoencoder, fitted on the model's own
training stream by `tools/train/fit_monitor.py`. With the real model, 5,000
scans per condition (`models/src/perception-1.0.0/monitor.json`):

| Condition | Flagged | Model right | Missed BRAKE |
|---|---|---|---|
| In-domain, held out | 0.1% | 92.0% | 10.0% |
| Motorway, 36 to 45 m/s | 100% | 89.8% | 10.1% |
| Creeping, 0.5 to 2.5 m/s | 100% | 84.1% | 28.1% |
| Wide road, edges 9 to 12 m | 96.4% | 79.6% | 13.4% |
| Tunnel walls 2.2 to 3.5 m (not caught) | 0.1% | 37.7% | 2.2% (19.4% false BRAKE) |
| Spray on 10 to 30% of beams | 31.5% | 70.7% | 9.8% |

The gap the monitor found, closed (0.6.2): perception 1.1.0 is trained down
to standstill. Both versions on the same 5,000 scans per condition
(`tools/train/compare_models.py`, `models/src/perception-1.1.0/compare-1.0.0.json`):

| Condition | 1.0.0 right / missed BRAKE | 1.1.0 right / missed BRAKE |
|---|---|---|
| Normal speeds, 3 to 35 m/s | 92.0% / 10.0% | 92.4% / 9.9% |
| Creeping, 0.5 to 2.5 m/s | 83.6% / 28.0% (all flagged) | 92.1% / 8.5% (0.4% flagged) |
| Standing still, 0 m/s | 83.3% / 19.4% | 92.6% / 4.1% |

## Latency, Linux development build [#latency-linux-development-build]

Machine: shared 2-vCPU Intel Xeon VM, Linux 6.18. Client and service on the
same machine.

| Request | Result |
|---|---|
| Perception, one request, round trip | 0.07 ms (0.018 ms of it in the runtime) |
| Planner, full plan (57 tokens) | 20.5 ms |
| Planner, 15 ms deadline, partial allowed | stopped at 15.2 ms with 36 tokens |
| Planner, 5 ms deadline | stopped at 5.2 ms, no tokens yet (still reading the prompt) |

Perception at 50 Hz with a 10 ms deadline at real-time priority 30, while the
planner is loaded:

| Run | Requests | p50 | p99 | Worst | Misses |
|---|---|---|---|---|---|
| `demo_mixed`, 2 planner clients, 15 s | 750 | 0.049 ms | 0.105 ms | 0.218 ms | 0 |
| `demo_mixed`, no planner, 10 s | 500 | 0.092 ms | 0.130 ms | 0.176 ms | 0 |
| `demo_drive`, 2 assistants + planner + lifecycle, 42 s (eight runs) | 1,800 to 2,100 each | 0.024 to 0.072 ms | 0.070 to 3.8 ms | 1.0 to 7.8 ms | 0 |

The LLM's CPU share (`demo_budget`, one planner client with 100 ms deadlines,
3 s per phase, from the service's per-thread CPU clocks): 99% of one core
with nothing else running, 8% with a real-time hog at priority 5 on each of
the 2 CPUs. Linux
has no budget to guarantee the LLM a share: real-time hogs starve every
ordinary thread, which only the kernel's real-time throttling (5% per CPU)
keeps from reaching zero.

Safety-loop wake-up lateness (the 20 ms tick), latest drive run: p99 0.038 ms,
worst 0.225 ms. In that run the perception client asked at priority 30 and
the service reported running its requests at priority 0; all language-model
work together used about one core. A median answer spent 0.014 ms in the
model and 0.058 ms on the trip through the service: on Linux, a socket
round trip costs four times the inference itself.

**Crash recovery.** The same run killed the service with SIGKILL at 38 s.
Its supervisor (`score-aip -W`) started a new one, the client library
reopened it and reloaded the perception model from the verified store, and
perception answered again 30 ms after the kill. One frame ran the fail-safe
(caution) in between; no deadline was missed and nothing collided.
`demo_restart`, which does nothing but this at 200 Hz, measured 6 ms.

**Restarts, measured alone (0.6.3).** `tools/measure_restart.sh` crashes a
supervised service ten times and times each restart with the same client.
0.6.2's supervisor noticed a death at its next 50 ms poll: median 51.0 ms.
0.6.3's wakes on SIGCHLD: median 5.3 ms, the resolution of the
measurement. Six crashes in a row, each right after start-up: 0.6.2 held
the restarts back 249, 447, 646 and 849 ms, then gave up and left the
service down; 0.6.3 brought it back every time, within 5.3 ms
(`results/linux-20261213/restart-0.6.3.txt`).

**What the Linux numbers say.** The median is fine and no deadline was
missed, but the tail moves from run to run, with worst cases up to 7.8 ms
against a 10 ms deadline. The client thread runs at real-time priority 30,
yet the service thread that serves it is an ordinary thread competing with
the LLM workers, because a socket carries no priority: the service itself
reports running those requests at priority 0. That is the gap the
QNX build closes: the resource manager thread that receives the request runs
at the client's priority, and the LLM workers are capped by
`SCHED_SPORADIC`.

## Footprint, Linux build [#footprint-linux-build]

| Item | Size |
|---|---|
| `score-aip` code (text) | 129 KB |
| Resident memory, idle | 2.3 MB |
| Resident memory, perception and planner loaded | 6.3 MB |
| Perception model file | 68 KB |
| Planner model file | 1.8 MB |
| `libscoreai.a` | 123 KB |

## QNX OS 8.0 [#qnx-os-80]

Produced by `scripts/qnx_run.sh all`: a `qcc` build from QNX SDP 8.0, then
QNX OS 8.0 booted in QEMU (2 vCPUs), committed under
`results/qnx-<date>-<time>/`: the same `demo_mixed` commands as the Linux
table above, the 42 s drive scenario, thread snapshots (`pidin`), the status
line showing `SCHED_SPORADIC` and the access control in force, a kernel
trace, and every demo's output.

The latest run, [`qnx-20261214-2025`](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/tree/main/results/qnx-20261214-2025), is a
clean build of commit 5da57a5 (release 0.6.24) run with KVM, so the guest runs on the real
CPU. With TCG (the default, which runs anywhere) QEMU emulates the CPU in
software and absolute times are several times slower. Either way the
comparison that matters is the tail against the median and against the
deadline under load. The Linux reference ran natively on a shared 2-vCPU
cloud VM, so its absolute times are not comparable with a virtual machine's
either: what carries over is what each kernel guarantees.

All 26 steps passed (`summary.txt`), and all 21 drive checks
(`check_drive.txt`). As expected on QNX, perception was served at its
client's priority (30, where Linux shows 0), and the LLM held to its 20%
sporadic budget with a priority-5 hog on every CPU (where Linux starves it
to 8%). The kernel trace
([kernel_trace.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/results/qnx-20261214-2025/kernel_trace.md)) shows none
of 100 perception requests preempted while the LLM kept CPU 1 busy.

Crash recovery includes QNX starting a new process, so it moves from run
to run. In this run (release 0.6.24) perception answered again 49 ms after
the drive's SIGKILL, with 2 fail-safe frames. The 0.6.22 run
([`qnx-20261214-1801`](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/tree/main/results/qnx-20261214-1801)) measured 167 ms with
8 fail-safe frames. Its service log shows where the time went: the black
box of the killed service says its last event was 86.1 ms before the
replacement started, against 6.2 to 26.2 ms for every other SIGKILL in
both runs. The client, the drive demo, the service core and the QNX code
are the same in the two builds (only the version number and the host-side
`qnx_run.sh` changed), so that was the operating system taking longer to
start the replacement that once, not a different recovery path. A hang is
different by design: the supervisor waits for the 500 ms heartbeat limit.

The QNX run also checks the drive trace on the host
(`results/qnx-*/check_drive.txt`), including that every perception request
ran inside the service at its client's priority, and `priority.txt` shows
the same for two clients at 10 and 30.

## Linux and QNX side by side [#linux-and-qnx-side-by-side]

| | Linux (`linux-20261213`) | QNX OS 8.0 (`qnx-20261214-2025`) |
|---|---|---|
| Perception p50 / p99 / worst, 2 LLM clients (`demo_mixed`, 50 Hz, 10 ms deadline) | 0.049 / 0.105 / 0.218 ms, 0 misses | 1.024 / 1.651 / 3.887 ms, 0 misses |
| The same with no LLM load | 0.092 / 0.130 / 0.175 ms, 0 misses | 0.645 / 1.502 / 2.587 ms, 0 misses |
| Drive scenario: p50 / p99 / worst, misses | 0.072 / 0.180 / 2.368 ms, 0 misses | 0.084 / 0.771 / 2.201 ms, 0 misses |
| Drive scenario: 20 ms tick wake-up lateness p99 / worst | 0.038 / 0.225 ms | 1.542 / 4.301 ms |
| Drive scenario: collisions, plans (full / partial / timeout) | 0, 42 (41 / 0 / 0) | 0, 43 (42 / 0 / 0) |
| Median answer: time in the model / trip through the service (IPC, checks, copies) | 0.014 / 0.058 ms | 0.019 / 0.065 ms |
| Priority a request ran at inside the service | 0 for a priority-30 client | 30 for a priority-30 client; `demo_priority`: 30 for 30, 10 for 10 |
| LLM CPU share, alone / with a priority-5 hog on every CPU (`demo_budget`) | 99% / 8% of a core (no budget) | 99% / 20% of a core (budget 20%) |
| Crash recovery: SIGKILL the service, time until perception answers again | drive: 30 ms, 1 fail-safe frame(s); `demo_restart`: 6 ms | drive: 49 ms, 2 fail-safe frame(s); `demo_restart`: 21 ms |
| Hang recovery: SIGSTOP the service, time until perception answers again (heartbeat, 500 ms limit) | 549 ms; black box: hung, no heartbeat | 473 ms; black box: hung, no heartbeat |
| Death notice: SIGKILL the service between two 20 ms ticks, time until the loop knows (QNX: _PULSE_CODE_COIDDEATH; Linux: POLLHUP) | 1.610 ms; answers again after 40 ms | 0.171 ms; answers again after 43 ms |
| Drive with the operating-domain monitor (0.6.0 on): answers flagged outside perception's trained domain, frames the lane rule held | 1057 flagged, 111 held | 1055 flagged, 111 held |
| Drive with perception 1.1.0 in shadow (0.6.18 on): scans compared before the crash test, agreement, dropped, the shadow's run time p99 | 1,850 compared, 87.6% agree, 0 dropped, p99 27 us | 1,851 compared, 87.6% agree, 0 dropped, p99 31 us |
| Operating-domain monitor (`demo_odd`): the service's verdict matches the offline one; wrong answers flagged; out-of-domain request refused | 6/6 match; 4 of 5 wrong answers flagged; refused 1; perception 1.1.0 installed, the creeping scan inside its domain and answered right, rolled back | 6/6 match; 4 of 5 wrong answers flagged; refused 1; perception 1.1.0 installed, the creeping scan inside its domain and answered right, rolled back |
| Black box after the crash: names the dead service and the request in flight | yes: killed by signal 9, planner in flight | yes: killed by signal 9, planner in flight |
| Safety lane: trusted client / untrusted client on the safety model, untrusted on the QM planner | opens / refused, planner opens (group rule) | opens / refused, planner opens, locked ability not retaken (kernel-checked ability) |
| Kernel trace (QNX tracelogger): perception requests preempted / client blocked p50, p99 / CPUs the LLM workers ran on | not recorded | 0 of 100 preempted, blocked 51.0 / 102.2 us, LLM on CPU 1 |
| Drive trace checks (`check_drive.txt`) | 17 pass, 0 fail | 21 pass, 0 fail |

Written by `python3 tools/compare_results.py results/linux-20261213
results/qnx-<stamp> --write docs/RESULTS.md` from each run's `results.txt`,
`drive_trace.jsonl`, `priority.txt` and `check_drive.txt`.

## Reproduce [#reproduce]

```sh
make test                                   # everything in the correctness table
scripts/linux_demo.sh                       # the drive scenario
scripts/qnx_run.sh all                      # the QNX run (docs/RUNBOOK_QNX.md)
```

---

*From [docs/RESULTS.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/RESULTS.md) in the repository.*