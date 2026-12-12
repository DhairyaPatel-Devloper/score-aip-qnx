# Video Script (≤3 minutes)

## 0:00–0:15 — Title Card
"score-aip-qnx: First S-CORE AI Platform on QNX 8.0"
Dhairya Patel & Harsh

## 0:15–0:45 — The Problem
"Eclipse S-CORE defines an AI Platform for safe inference on vehicles.
QNX is Priority 1. But the spec is just a draft — no implementation exists.
We built the first one."

[Show: S-CORE spec page with 'status: draft' highlighted]

## 0:45–1:15 — Architecture (30 seconds)
"Our service runs at /dev/score/aip. Any process can load models,
run inference with deadlines, and get results — or a clean cancel."

[Show: Architecture diagram from README]

"Under the hood: a thread pool, priority inheritance, secpol checks,
sealed shared memory, and QPLMS crash recovery. All QNX kernel primitives."

## 1:15–2:00 — Live Demo (45 seconds)
"Let me show you. Here's QNX 8.0 booting in QEMU."

[Terminal: QEMU boot, then:]
```
# score-aip -b stub -v &
score-aip: listening on /dev/score/aip

# demo_deadline
```

"The perception model (50ms) completes fine.
But the LLM planner (2000ms) has a 200ms deadline.
Watch — it's cancelled at 208 milliseconds, not 2000."

[Highlight: latency=208686 us, status=deadline expired]

"Without the deadline, it takes the full 2 seconds."

[Show: Test 2 output — both succeed, LLM at 2199794 us]

## 2:00–2:20 — Security Demo (20 seconds)
"Now the fuzz test: 2000 random payloads. Service stays alive.
A child process tries to steal a model — blocked with EPERM."

[Show: demo_fuzz output — all PASS]

## 2:20–2:40 — What Makes It Unique (20 seconds)
"This is the first implementation of S-CORE's AI Platform — anywhere.
1950 lines of clean C. 10+ QNX-specific APIs. Red-team hardened.
Production-ready architecture in a hackathon timeline."

## 2:40–3:00 — Closing
"score-aip-qnx. Apache-2.0. Ready for upstream."

[Show: GitHub repo, README]

---

## Video Production Notes
- No third-party trademarks or copyrighted music (hackathon rule)
- Screen recording of terminal only — no slides needed
- Use `asciinema` or screen capture of the QEMU terminal
- Keep it under 3 minutes strictly
