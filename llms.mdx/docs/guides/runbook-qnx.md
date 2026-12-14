# Run it on QNX (/docs/guides/runbook-qnx)

Everything needed to build score-aip with the QNX SDP, run it in QEMU,
collect results for the submission and drive the live demo for the video.
Time: about 15 minutes of work plus 10 minutes of waiting.

**Handing this to a helper** (a teammate, or an agent on a laptop with the
SDP): the whole job is these six lines, in order. Sign-ins (myQNX for the
SDP, GitHub for the push) are done by a person.

```sh
git clone https://github.com/DhairyaPatel-Devloper/score-aip-qnx && cd score-aip-qnx
scripts/qnx_run.sh doctor                 # fix every "needs" line it prints, then run it again
scripts/qnx_run.sh all                    # build with qcc, boot QNX, run everything (5 to 8 min)
cat results/qnx-*/summary.txt             # the goal: every line ends rc=0
python3 tools/compare_results.py results/linux-20261213 results/qnx-*/ --write docs/RESULTS.md
cp results/qnx-*/VIDEO_SCRIPT.md docs/VIDEO_SCRIPT.md   # the video storyboard with the QNX numbers
git checkout -b results/qnx-run && git add results/qnx-*/ docs/RESULTS.md docs/VIDEO_SCRIPT.md && git commit -m "results: QNX QEMU run" && git push -u origin HEAD
```

Send back: the doctor output if it is not ready, the build error if the
build fails (section 1), or `summary.txt` and the branch name when it
worked. Do not edit source files to make the build pass; report the error
instead.

## 0. Prerequisites (once) [#0-prerequisites-once]

- QNX SDP 8.0 installed, usually `~/qnx800` (`qnxsdp-env.sh` inside).
- `qemu-system-x86_64`, `mtools`, `dosfstools` (`sudo apt install qemu-system-x86 mtools dosfstools`).
- A QNX QEMU image:

```sh
source ~/qnx800/qnxsdp-env.sh
mkdir -p /tmp/qimg && cd /tmp/qimg
mkqnximage --type=qemu --arch=x86_64 --build
ls output/ifs.bin output/disk-qemu        # both must exist
```

If your image lives elsewhere, set `IMAGE_DIR=/path/to/output` for the
commands below.

Then let the script check all of it:

```sh
scripts/qnx_run.sh doctor
```

Every `needs` line comes with its fix; `note` lines do not block the run.
If it reports that KVM is usable, prefix the test commands with
`ACCEL=kvm`: QEMU then runs the guest on the real CPU instead of emulating
it, so the latencies in the results are close to what hardware gives. The
accelerator used is written to `target.txt` in the results, so the numbers
are never mistaken for the other kind.

## 1. Build with qcc [#1-build-with-qcc]

```sh
cd score-aip-qnx
git checkout main && git pull
scripts/qnx_run.sh build
```

Expected: `build/qnx-x86_64/` holds `score-aip`, `scoreai`, `libscoreai.a`
and the `demo_*` programs, and `file build/qnx-x86_64/score-aip` reports an
x86-64 ELF for QNX.

If the build fails:

| Symptom | Fix |
|---|---|
| `cannot find -lsecpol` | `make TARGET=qnx SECPOL=0`: builds without libsecpol (access control then allows everything, `scoreai status` says so). Tell Harsh. |
| `cannot find -lsocket` | Only `demo_drive` needs it. Remove `-lsocket` from `DEMOLIBS` in the Makefile and report it. |
| `cannot find -lslog2` or `sys/slog2.h` missing | `make TARGET=qnx SLOG2=0` (logs go to stderr only) and report it. |
| `'_NTO_TRACE_USERFIRST' undeclared` in `os/qnx/aip_server_qnx.c` | Fixed in 0.6.21: `git checkout main && git pull`. The file did not include `<sys/trace.h>`, and the compile check's stub headers hid it. |
| A compile error in `backends/backend_onnx.c` (`dlfcn.h`, the ONNX Runtime header) | `BACKENDS="stub mlp llm" scripts/qnx_run.sh all`: builds without the ONNX Runtime adapter; nothing else in the run uses it. Send the error. `scripts/qnx_run.sh doctor` compiles this file first and says so. |
| A compile error in `os/qnx/aip_nocode_qnx.c` (`PROCMGR_AID_PROT_EXEC` or `PROCMGR_AID_PROT_WRITE_AND_EXEC` undeclared) | `NOCODE=0 scripts/qnx_run.sh all`: `-X` then refuses to start, so only the third instance (`nocode.txt`) fails; every other result is unaffected. Send the error. The doctor compiles this file first too. |
| Any other compile error in `os/qnx/*.c` | Send the full error text. These files are compile-checked against stub headers written from the QNX docs; a real-header difference is exactly what this step can reveal. |
| Stale objects after `git pull` | `make clean` (header dependencies are tracked, but a clean build costs 20 s) |

## 2. Run everything and collect results [#2-run-everything-and-collect-results]

```sh
scripts/qnx_run.sh test          # or: scripts/qnx_run.sh all   (build + test)
```

The script packs the binaries, the signed packages and two guest scripts on
a FAT disk, boots QNX headless (TCG, 2 vCPUs), mounts the disk and runs
`scripts/guest/run_all.sh` on the target. Progress lines (`== lifecycle`,
`== deadline`, ...) appear as the demos run; the whole run takes 5 to 8
minutes. At the end the results are copied to `results/qnx-<date>-<time>/`:

| File | Content |
|---|---|
| `summary.txt` | every step with its exit code (all `rc=0` is the goal) |
| `results.txt` | the `RESULT` lines: `mixed`, `mixed_idle`, `drive` |
| `status.txt`, `status_after.txt` | `scoreai status`: OS `qnx`, QM scheduling (`SCHED_SPORADIC ...`), access control |
| `pidin_threads.txt` | five thread snapshots during the mixed benchmark |
| `status_live.txt` | `cat /dev/score/status` 30 s into the drive: every model busy |
| `status_file.txt` | `cat /dev/score/status` after the drive (the crash test at 38 s restarted the service, so it says `supervised (1 restart)`): models, latency, CPU time, the priority each model's last request ran at, packages |
| `async.txt` | `demo_async`: one thread, a 50 Hz safety loop and LLM answers by pulse |
| `restart.txt`, `status_restarted.txt` | `demo_restart`: SIGKILL the service mid-use, time until the same session answers again; `status_restarted.txt` has the black box's `Last crash:` line |
| `safety_gate.txt` | `demo_safety_gate`: a child without `scoreai/safety` is refused perception, keeps the planner, cannot take the ability back |
| `nocode.txt`, `service3.log` | a third instance started with `-X`: perception and the planner still answer once it can no longer map new code; its status file and log |
| `blackbox_live.txt` | `scoreai blackbox`: the flight recorder read from `/dev/shmem` after the drive |
| `scoreai-postmortem-*.txt` | the post-mortems the restarted service wrote (the drive's crash test and `demo_restart`) |
| `slog2.txt` | the service's log from slogger2, if `slog2info` is in the image |
| `drive.txt`, `drive_trace.jsonl` | the drive scenario; the trace replays in the dashboard |
| `budget.txt` | the LLM's CPU share alone and with a priority-5 hog on every CPU |
| `lifecycle.txt` ... `secpol.txt` | each demo's output |
| `service.log`, `service2.log`, `service3.log` | the services' own logs |
| `wait.txt` | `scoreai wait` for each service the script starts: `score-aip 0.6.3 is up (pid N) after X ms`, the resource manager's start-up time under this QEMU |
| `score-aip.kev` | a 2 s tracelogger capture of the mixed benchmark (opens in the Momentics System Profiler) |
| `kernel_trace.txt.gz`, `kernel_trace.md`, `kernel_trace.svg` | the capture as `traceprinter` text, and what `tools/kernel_trace.py` reads in it: perception clients' blocked time and model time from kernel timestamps, preemptions, the CPUs the LLM workers ran on, CPU time by role, and a timeline |
| `check_drive.txt`, `compare.md`, `VIDEO_SCRIPT.md` | written on this computer once the guest is done (again with `scripts/qnx_run.sh results <folder>`): the drive trace checked, QNX next to the Linux reference, the video storyboard filled with this run's numbers |
| `libs.txt` | which shared libraries came from the payload because the image lacked them (usually empty) |
| `console.log` | the whole serial console |

What good looks like:

- `status.txt` shows `score-aip on qnx` and `QM workers: 1, SCHED_SPORADIC prio 10 (budget 20 ms / 100 ms), then 2`.
  If it says `SCHED_RR ... (sporadic refused: ...)`, keep the result and send it.
- `results.txt`, line `tag=qnx-qemu demo=drive`: `misses=0 collisions=0`.
- `priority.txt`: `inside the service: slow request ran at priority 10,
  urgent at 30` and the check `each request ran at its client's priority
  (message-driven priority inheritance)` passing. This is the direct proof:
  the service read its own thread's `sched_curpriority` while serving each
  request.
- `status_live.txt` and `status_file.txt`: the `perception` row has `PRIO 30` and `FROM 30`.
- `drive.txt`: near the end, `crash test: score-aip (pid N) killed with SIGKILL`
  then `service back after N ms`; `check_drive.txt` passes "perception came
  back after the crash test".
- `restart.txt`: `demo_restart: PASS`, with the outage in milliseconds (the
  supervisor wakes on SIGCHLD, so it is the service's own start-up time) and
  `black box: pid N (v0.6.x) died after ... killed by signal 9; in flight:
  planner for pid M`; then the hang: `froze the service (pid N) with
  SIGSTOP`, `back after ... ms` (about the 500 ms hang limit plus the
  restart) and `black box: ... hung, no heartbeat for ... ms`.
  `service.log` has `supervisor: service pid N stopped answering`, and no
  `start-up failure` line (that would mean a pause after a crash).
- `wait.txt`: `score-aip 0.6.x is up (pid N) after X ms` for each service
  the script started: the resource manager's start-up time on this QEMU.
- `safety_gate.txt`: `demo_safety_gate: PASS` (5 checks). If it says the
  service runs without the safety ability, `service.log` tells why
  `procmgr_ability_create()` failed.
- `status.txt`: `Lockdown: 30 abilities denied and locked after start-up`.
  `Lockdown: none` means `procmgr_ability()` refused the list; the reason is
  in `service.log` (the service keeps running either way).
- `nocode.txt`: a perception answer, a plan, then the third instance's
  status file with `lockdown:   32 abilities denied and locked after
  start-up` and `code:       no new code after start-up (-X: ...)`, and its
  log line `no new code after start-up (-X): prot_exec and
  prot_write_and_exec denied and locked`. If `service3.log` says `-X: no new
  code after start-up could not be put in force`, the third instance
  refused to serve without it (that is the design); the reason follows,
  and the other results are not affected.
- `admission.txt` (when the host had python3-cryptography to sign
  perception-xl): `activate: BUDGET_EXCEEDED (refused: p99 ... over the
  2.0 ms budget ...)`, `install rc=3`, perception-xl `verified` but not
  active, and the status file's `admission:` line. perception 1.0.0's own
  admission (`admitted: p99 ...`) is in `service.log`.
- `odd.txt`: `demo_odd: PASS`; the service's verdict matches the offline
  one for all 6 scans (`agree=6` in the RESULT line), the motorway scan says
  `OUTSIDE: ego_speed ... above the trained 35.08`, and with
  `SCOREAI_F_IN_DOMAIN` it is refused. Section 4 installs perception 1.1.0
  (`admitted: ... model + monitor`), the creeping scan is `inside`, and the
  rollback returns 1.0.0 (`upgrade=1 inside_1_1=1 rolled_back=1`).
  `status_file.txt` has a
  `domain monitor (flags): checked ...` line under perception; after the
  drive it counts the frames below the trained speeds.
- `death.txt`: `demo_death: PASS`; the loop was told by a
  `_PULSE_CODE_COIDDEATH` pulse a fraction of a millisecond after the kill,
  naming the library's own connection.
- `kernel_trace.md`: perception requests found (`safety_jobs` in the
  RESULT line well above 0), `No preemption` (or a short list of who
  preempted), and `The service confined them to CPU 1 ... the kernel kept
  them there`. If it says no score-aip events were found, send
  `tracelogger.txt`, `traceprinter.err` and the first 50 lines of
  `kernel_trace.txt.gz`: the parser may need adjusting to this traceprinter.
- `async.txt`: `demo_async: PASS`: plans collected by pulse, no perception
  miss, every safety request at priority 30. If it reports a pulse that was
  not delivered (`service.log`: "pulse not delivered"), send the log.
- `status.txt`: the QM line ends `on CPU 1` (the runmask). If `service.log`
  says the runmask was refused, the workers ran on any CPU; keep the result.
- `pidin_threads.txt`: the QM worker thread with the sporadic policy, at
  priority 10 while it has budget and 2 after. A pool thread shows priority
  30 only if a snapshot happens to catch it serving the perception client
  (about 50 µs every 20 ms), so do not expect it in every snapshot;
  `priority.txt` and `status_file.txt` above are the real evidence.
- `budget.txt`: phase 1 near 100% of one core, phase 2 (priority-5 hogs on
  every CPU) near the 20% budget, and both checks passing. If it says
  `budget check skipped`, the sporadic policy or real-time priorities were
  refused; keep the result and send it.
- `secpol.txt`: `demo_secpol: PASS`, with denials counted.
- `fuzz.txt`: `demo_fuzz: PASS`, with `1500 hostile inputs to perception:
  ... answered, ... refused outside its domain, ... rejected as invalid, ...
  timed out, 0 other`: random inputs went through the domain monitor and
  the model on QNX too, and every reply was a defined outcome.

Then commit the results (they are the evidence the judges see), with the
side-by-side table in docs/RESULTS.md filled from them:

```sh
python3 tools/compare_results.py results/linux-20261213 results/qnx-*/ --write docs/RESULTS.md
cp results/qnx-*/VIDEO_SCRIPT.md docs/VIDEO_SCRIPT.md
git add results/qnx-*/ docs/RESULTS.md docs/VIDEO_SCRIPT.md && git commit -m "results: QNX QEMU run" && git push
```

`compare.md` in the results folder holds the same table; the end of
`scripts/qnx_run.sh test` prints it. `VIDEO_SCRIPT.md` there is the video
storyboard with this run's numbers, and it names any scene the run does not
support. `scripts/qnx_run.sh results results/qnx-<date>-<time>` does these
steps on this computer again (the drive check, the table, the kernel trace
report, the storyboard), with no QNX needed.

`score-aip.kev` can be large; if it is over 20 MB, leave it out and keep it
locally.

## 3. Live demo (for the video) [#3-live-demo-for-the-video]

```sh
scripts/qnx_run.sh live
```

QEMU boots with the console in your terminal and port 8080 forwarded. At the
QNX prompt type:

```sh
mount -t dos /dev/hd1t6 /mnt || mount -t dos /dev/hd1 /mnt; . /mnt/live.sh
```

Open `http://localhost:8080` in a browser on the host: the dashboard is
served by `demo_drive` on QNX, live. The shell stays free; good things to
show next to the browser:

```sh
scoreai status            # qnx, SCHED_SPORADIC, access control in force
cat /dev/score/status     # the same service as a plain file: models, latency, packages
pidin -p score-aip        # threads, priorities, policies
slog2info -b score-aip    # the service's log in slogger2
scoreai top               # per-model latency, timeouts, partial results
scoreai pkg list          # versions, active, last-known-good
```

`. /mnt/live.sh tty` runs the terminal dashboard in the foreground instead
(refreshes at 2 Hz over the serial line). Quit QEMU with `Ctrl-A x`.

If the browser cannot connect, check inside QNX that networking is up
(`ifconfig`; the address should be 10.0.2.15). The demo itself does not need
the network; only the browser view does.

## 4. Raspberry Pi 5 or other aarch64 targets [#4-raspberry-pi-5-or-other-aarch64-targets]

```sh
make TARGET=qnx ARCH=aarch64le
```

Copy `build/qnx-aarch64le/` (binaries), `models/packages`,
`models/trust/dev.pub`, `models/deploy.conf` and `scripts/guest/run_all.sh`
to the target, adjust the paths at the top of `run_all.sh` (it expects the
payload at `/mnt` and writes to `/data`), and run it.

## 5. If something fails on the target [#5-if-something-fails-on-the-target]

Boot with `scripts/qnx_run.sh live`, run the steps of `run_all.sh` by hand
and collect:

```sh
cat /data/score-aip.log
scoreai status
pidin -p score-aip
```

The service logs every refused request with `-v`. Restart it with
`slay score-aip` and the command from `live.sh` plus `-v`.

---

*From [docs/RUNBOOK_QNX.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/RUNBOOK_QNX.md) in the repository.*