# Demo video script (2:55, score-aip 0.6)

Rules from the hackathon: under three minutes, public on YouTube, shows the
project running on its intended device (here QNX OS 8.0 in QEMU), no
third-party trademarks or copyrighted music. Use no music, or music you made
or that is licensed for it.

## Before recording

1. `scripts/qnx_run.sh live`, then in the QNX shell:
   `mount -t dos /dev/hd1t6 /mnt || mount -t dos /dev/hd1 /mnt; sh /mnt/live.sh`
2. Browser at `http://localhost:8080`, full screen, 1920×1080.
3. Terminal next to it with the QNX console, large font (at least 18 pt).
4. Record the screen at 1080p, 30 fps. Speak slowly; leave a beat after each
   number.
5. Restart `live.sh` just before recording so the timeline starts at 0 s: the
   tamper events come at 8, 11 and 14 s, the upgrade at 17 s, the rollback at
   27 s, the sensor fault at 33 s.

## Shots

| Time | Screen | Narration |
|---|---|---|
| 0:00–0:12 | Dashboard, car braking for a pedestrian, beams turning red | "A car runs its braking AI and an AI co-pilot on the same computer. One must answer in milliseconds, every time. The other can wait. This is score-aip, on QNX." |
| 0:12–0:27 | QNX console: `cat /dev/score/status` | "One QNX resource manager owns every model, and like everything on QNX it is a file you can read. Safety models run at the caller's priority; the language model runs on sporadic-scheduled workers with a CPU budget." Point at `qnx`, `SCHED_SPORADIC`, `heartbeat`, the model table. |
| 0:27–0:48 | Dashboard: perception panel, latency chart against the 10 ms line, planner text typing | "Fifty times a second, the perception model gets 64 range beams and decides: clear, caution, brake. Its deadline is 10 milliseconds. Meanwhile the co-pilot writes advice, and two assistant apps hammer the same language model. Deadline misses: zero." |
| 0:48–1:14 | Dashboard decisions list at 8 to 17 s, then the QNX console: `scoreai pkg install /mnt/xl/perception-xl-1.0.0` | "Now someone pushes a forged planner under a released version: refused. A model edited after signing: refused. A package signed by an unknown key: refused. Then the real 1.1.0 arrives: verified, activated. And a perception network five hundred times bigger, properly signed? The service measures it on this computer first: too slow for its two-millisecond budget. Refused, before it could miss a single deadline." |
| 1:14–1:26 | Rollback at 27 s, then sensor fault at 33 s (hatched SENSOR FAULT badge, car slowing) | "Its health check fails, so we roll back to the approved last-known-good. When the sensor is blinded, the model says sensor fault and the car stops safely." |
| 1:26–1:40 | Crash test at 38 s: the decisions list shows the kill, "service back after N ms" and the "black box:" line; cut to `death.txt` for two seconds | "Now we kill the AI service itself. QNX tells the car's software at once, with a death pulse, cleans up the dead server, and a supervisor starts a new one. Back in milliseconds. And the new service read the old one's black box: killed by signal 9, and the request it was serving." |
| 1:40–1:52 | QNX console after the drive: `scoreai freeze`, then `scoreai status`, zoomed on `Last crash: ... hung, no heartbeat for ... ms` | "A frozen service is worse than a dead one: on QNX its clients wait for it even past their deadlines. So it sends a heartbeat every 50 milliseconds. Half a second of silence, and the supervisor replaces it." |
| 1:52–2:04 | QNX console: `scoreai plan -d 15 "SCENE pedestrian 18m ego 42kmh wet"`, then `-d 5` | "Deadlines are enforced by the QNX kernel: when the timeout fires, the service gets an unblock pulse, stops the model mid-sentence and still answers. Half a plan in 15 milliseconds; with 5, nothing, and no CPU wasted." |
| 2:04–2:18 | `cat /dev/score/status` zoomed on `PRIO` and `FROM`, then `results/qnx-*/kernel_trace.svg` | "Why QNX? The thread serving a request runs at its caller's priority: 30 for the brake model. And the QNX kernel's own trace shows every perception request served without being preempted." Read the numbers from `kernel_trace.md`. |
| 2:18–2:30 | QNX console: `scoreai perceive 60 41`, then `scoreai perceive -s 60 41`; cut to the dashboard at 23 s, the amber "Outside its training" line | "Perception was trained up to 35 metres per second. At 41, its answer comes back flagged, or refused. In our own drive, this caught the car creeping at a pedestrian." |
| 2:30–2:38 | QNX console: `demo_safety_gate`, then `scoreai status`, zoomed on `Safety lane` and `Lockdown` | "Only apps the system trusts get the safety lane, and the service locks away thirty abilities once it runs." |
| 2:38–2:46 | `docs/UPSTREAM.md`, the two upstream pull requests, `docs/AUDIT.md` | "Fixes sent upstream to Eclipse S-CORE, a codelab for QNX, and our own audit." |
| 2:46–2:55 | Dashboard, then the repo URL | "score-aip 0.6: safe AI, fast AI, and AI that knows its limits, on QNX. Open source." |

## On-screen text (lower thirds)

- 0:12 "QNX resource manager: /dev/score/aip"
- 0:27 "Safety domain: inline at the client's priority, 10 ms deadline"
- 0:48 "Signed packages: Ed25519 + SHA-256 (Eclipse S-CORE draft) + timing admission on the target"
- 1:26 "SIGKILL → _PULSE_CODE_COIDDEATH → supervisor restart → reconnect → black box report"
- 1:40 "Heartbeat every 50 ms → 500 ms of silence → kill, restart, black box: hung"
- 1:52 "TimerTimeout() → unblock pulse → partial result"
- 2:04 "Kernel trace: tracelogger + trace_logi() events → tools/kernel_trace.py"
- 2:18 "Operating-domain monitor: signed in the package, checked before every answer"
- 2:24 "The gap it found, closed: perception 1.1.0 misses 8.5% of brakes at creeping speed (1.0.0: 28%)"
- 2:30 "Custom ability scoreai/safety: procmgr_ability_create() + ConnectClientInfoAble()"

## Crash test on camera

`scripts/qnx_run.sh live` crashes the service once, 38 s into the first
drive. For another take, type `scoreai crash` in the QNX shell at any time:
the dashboard shows the kill, "service back after N ms" and the black box
line. `scoreai blackbox` in the shell shows the recorder itself.

## Hang test on camera

Do it after the drive has finished: `scoreai freeze`, wait a second, then
`scoreai status`. The `Last crash:` line says `hung, no heartbeat for ...
ms`, and the `Supervisor:` line counts one more restart. During a drive, a frozen
service would hold the drive loop's synchronous perception call until the
supervisor replaces it (up to about 550 ms), which is the point of the
feature but not a good shot. The kernel trace shot needs the files from
`scripts/qnx_run.sh all` (`results/qnx-*/kernel_trace.svg`).

## After recording

Upload to YouTube as public, title "score-aip: safety AI and an LLM side by
side on QNX OS 8.0", and paste the link into DEVPOST.md and the README.
