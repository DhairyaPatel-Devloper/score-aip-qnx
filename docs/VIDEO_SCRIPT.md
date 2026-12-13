# Demo video script (2:50)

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
| 0:12–0:30 | QNX console: `cat /dev/score/status` | "One QNX resource manager owns every model, and like everything on QNX it is a file you can read. Safety models are served at the caller's priority; the language model runs on sporadic-scheduled workers with a CPU budget; access is checked with QNX security policy." Point at `qnx`, `SCHED_SPORADIC`, `access`, the model table. |
| 0:30–0:55 | Dashboard: perception panel, latency chart against the 10 ms line, planner text typing | "Fifty times a second, the perception model gets 64 range beams and decides: clear, caution, brake. Its deadline is 10 milliseconds. Meanwhile the co-pilot writes advice, and two assistant apps hammer the same language model. Deadline misses: zero." |
| 0:55–1:20 | Dashboard decisions list at 8 to 17 s | "Now someone pushes a forged planner under a released version: refused. A model edited after signing: refused. A package signed by an unknown key: refused. Then the real 1.1.0 arrives: signature and hashes verified, activated." |
| 1:20–1:35 | Rollback at 27 s, then sensor fault at 33 s (hatched SENSOR FAULT badge, car slowing) | "Its health check fails, so we roll back to the approved last-known-good. And when the sensor is blinded, the model says sensor fault and the car stops safely." |
| 1:35–1:45 | Crash test at 38 s: the decisions list shows the kill and "service back after N ms"; the "Crash recovery" row | "Now we kill the AI service itself, with SIGKILL. QNX cleans up the dead server at once, a supervisor starts a new one, and the car's software reconnects on its own. Back in milliseconds; the car only saw one cautious frame." |
| 1:45–2:00 | QNX console: `scoreai plan -d 15 "SCENE pedestrian 18m ego 42kmh wet"`, then `-d 5` | "Deadlines are enforced by the QNX kernel. The client arms a timeout; when it fires, the kernel sends the service an unblock pulse, the service stops the model mid-sentence and still answers: here, half a plan in 15 milliseconds; with 5, nothing, and no CPU wasted." |
| 2:00–2:20 | QNX console: `demo_priority`, then `cat /dev/score/status` zoomed on the `CPU s`, `PRIO` and `FROM` columns | "Why QNX? With message passing, the thread serving a request runs at its caller's priority. The service reports it itself: 30 for the urgent client, 10 for the slow one, and 30 for perception. The language model's workers lose their priority once their sporadic budget is spent, and per-thread CPU clocks show what each model really costs. A Linux socket server stays at its own priority." |
| 2:20–2:38 | `docs/UPSTREAM.md` and `docs/CODELAB.md` scrolling | "We implemented the Eclipse S-CORE model package draft, found nine gaps in it, fixed each in code, and wrote a codelab that takes you from a model file to a signed, deadline-bound service in 45 minutes." |
| 2:38–2:50 | Dashboard, then the repo URL | "score-aip: safe AI and fast AI, side by side, on QNX. Everything is open source; one command runs it." |

## On-screen text (lower thirds)

- 0:12 "QNX resource manager: /dev/score/aip"
- 0:30 "Safety domain: inline at the client's priority, 10 ms deadline"
- 0:55 "Signed packages: Ed25519 + SHA-256 (Eclipse S-CORE draft)"
- 1:35 "SIGKILL → supervisor restart → client reconnect"
- 1:45 "TimerTimeout() → unblock pulse → partial result"
- 2:00 "Priority inheritance, read from sched_curpriority + SCHED_SPORADIC"

## Crash test on camera

`scripts/qnx_run.sh live` crashes the service once, 38 s into the first
drive. For another take, type `scoreai crash` in the QNX shell at any time:
the dashboard shows the kill and "service back after N ms".

## After recording

Upload to YouTube as public, title "score-aip: safety AI and an LLM side by
side on QNX OS 8.0", and paste the link into DEVPOST.md and the README.
