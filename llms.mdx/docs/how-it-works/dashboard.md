# The drive and the dashboard (/docs/how-it-works/dashboard)

`demo_drive` is a 42-second drive on a simulated road: a car at up to 89 km/h, a 64-beam range sensor, a pedestrian in its lane, on dry, wet and icy road. Every 20 ms the brake loop asks perception for a decision, two assistant apps keep the LLM busy, and the drive injects one fault after another. The dashboard shows all of it, live.

<DemoEmbed t={1} height={620} />

## What happens, and when [#what-happens-and-when]

Each moment opens the [drive demo](/demo) at that second.

<Moments />

## What the dashboard shows [#what-the-dashboard-shows]

<Cards>
<Card title="The road" description="The car, the obstacle in its lane, and only the sensor beams that hit something. The car's brake lights come on with BRAKE." />

<Card title="The safety lane" description="Every perception answer against the 10 ms deadline, its p50, p99 and worst, the misses, and the priority it ran at." />

<Card title="The co-pilot lane" description="The last plan, its time, whether it was whole or partial, and the load the assistant apps put on the LLM." />

<Card title="The models" description="Active versions, the last-known-good, shadow agreement, the operating-domain verdict, and every lifecycle event." />

<Card title="The service" description="Its version, its restarts, the outage of the last one, and how the QM lane is scheduled." />

<Card title="The timeline" description="The whole drive with every event on it. In a replay, click anywhere to jump there." />
</Cards>

## How the frames travel [#how-the-frames-travel]

<Mermaid caption="Live on the target, and recorded for replays: the same frames, the same page." chart="flowchart LR\nsubgraph target[\"QNX OS 8.0 target\"]\n  drive[\"demo_drive<br/>brake loop, assistants, faults\"] -- \"scoreai_invoke()\" --> svc[\"score-aip\"]\n  drive --> http[\"drive_http.h<br/>port 8080\"]\nend\nhttp -- \"GET /\" --> page[\"the dashboard<br/>(one HTML file, fonts inside)\"]\nhttp -- \"GET /events, a frame every 100 ms\" --> page\nhttp -- \"GET /state\" --> script[\"a script or health check\"]\ndrive -- \"-T drive_trace.jsonl\" --> trace[(\"the trace,<br/>in the results\")]\ntrace -- \"tools/make_replay.py\" --> replay[\"a replay page:<br/>the same dashboard, a transport bar\"]\nclassDef paint fill:#FFD400,stroke:#FFD400,color:#05080B\nclassDef lane fill:#151d25,stroke:#8a949e,color:#f3f5f6\nclassDef stop fill:#2a1416,stroke:#FF5A4E,color:#ffd9d6\nclassDef go fill:#0f2219,stroke:#31D07C,color:#d6ffe8\nclass page,replay paint\n" />

The page needs nothing else: no internet, no build step, no server but the target. QEMU forwards the target's port 8080 to the host, so `./twinlane qnx` opens it in your browser. Every endpoint, and every field of a frame, is in the [HTTP reference](/docs/reference/http).

## Replays [#replays]

The frames recorded with `demo_drive -T` make a trace, and `tools/make_replay.py` turns a trace into a page with the dashboard and a transport bar: play and pause, five-second jumps, speeds from 0.5 to 4x, a scrubber, and keys (space, arrows). Query parameters and a small message API let another page drive it:

| Parameter or message | What it does |
|---|---|
| `?t=20.95` | open at 20.95 s |
| `?still` | show one frame, no playback |
| `?embed` | hide the transport bar |
| `postMessage({type: "twinlane", cmd: "seek", t: 38})` | jump to 38 s |
| `cmd: "play"`, `"pause"`, `"toggle"`, `"speed"` (with `x`) | control playback |
| the page posts `{type: "twinlane-state", t, playing, speed, end}` | so the parent can follow |

The [drive demo](/demo) is built that way: its list of moments seeks the replay inside it, and it switches between the QNX run and the Linux run.

## The checks on the trace [#the-checks-on-the-trace]

After the QNX run, `check_drive.txt` checks the trace on the host: no perception deadline missed, no collision, every perception request served at its client's priority, the crash and its recovery, the refusals, the upgrade and the rollback. All <Num of="run.checks" /> passed; they are listed on the [results page](/docs/results#the-drive-checked).