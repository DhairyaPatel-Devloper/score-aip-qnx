# Architecture (/docs/how-it-works/architecture)

score-aip is one process, `score-aip`, that owns every AI model on the machine. Applications link the client library `libscoreai` and talk to the service through the operating system's IPC: QNX message passing on the target, a UNIX socket on a Linux development host. The same core, runtimes, packages and API run on both. Only the transport and the platform hooks differ, and those differences are the point of the QNX build.

## The big picture [#the-big-picture]

<Mermaid caption="Every app goes through one client library and one service. On QNX each request is a message to a resource manager." />

## Two lanes inside one service [#two-lanes-inside-one-service]

Each package gets a domain from the deployment configuration (`models/deploy.conf`), not from the package itself. Scheduling is an integration decision, and the S-CORE package draft keeps it out of the manifest too.

| | Safety lane | Co-pilot lane (QM) |
|---|---|---|
| Example | perception classifier: CLEAR, CAUTION, BRAKE | LLM co-pilot planner |
| Where it runs | inline, in the resource manager thread that received the request | on budgeted worker threads, confined to chosen CPUs (`-Q cpu=1`: a runmask on QNX) |
| At what priority | the client's (QNX message-driven priority inheritance) | `SCHED_SPORADIC`: priority 10 for 20 ms of each 100 ms, then priority 2 |
| Reply | when the handler finishes | deferred: `_RESMGR_NOREPLY` now, `MsgReplyv()` later |
| Queueing | none | ordered by client priority, then deadline |
| At the deadline | stopped at the next safe point, `ETIMEOUT` | the same, or the tokens so far if the caller allows it |
| Runtimes allowed | native ones that never allocate while running | any, ONNX Runtime included |

A safety request never waits behind an LLM generation: no queue, no shared worker, and on QNX the thread serving it runs at the priority of the thread that asked. How each lane works, step by step: [the safety lane](/docs/how-it-works/safety-lane) and [the co-pilot lane](/docs/how-it-works/copilot-lane).

## The processes, and what outlives them [#the-processes-and-what-outlives-them]

The service never runs alone. `score-aip -W` starts it as a child and watches it, and two small shared-memory objects carry what must survive a crash.

<Mermaid caption="The supervisor restarts the service on a crash or a missed heartbeat. The black box survives the process that wrote it." chart="flowchart LR\nsup[\"score-aip -W<br/>supervisor\"] -- \"posix_spawnp()<br/>restarts on death\" --> srv[\"score-aip<br/>the service\"]\nsrv -- \"beats every 50 ms\" --> hb[(\"/scoreai-hb-pid<br/>heartbeat\")]\nsup -- \"reads every 50 ms,<br/>SIGKILL after 500 ms silent\" --> hb\nsrv -- \"last 64 events,<br/>lock-free ring\" --> bb[(\"/scoreai-bb_dev_score_aip<br/>black box\")]\nsrv2[\"the next instance\"] -- \"reads the dead one's,<br/>writes a post-mortem\" --> bb\nsrv -- \"attaches\" --> dev[\"/dev/score/aip<br/>/dev/score/status\"]\nsrv --> store[(\"package store<br/>atomic renames\")]\nclassDef paint fill:#FFD400,stroke:#FFD400,color:#05080B\nclassDef lane fill:#151d25,stroke:#8a949e,color:#f3f5f6\nclassDef stop fill:#2a1416,stroke:#FF5A4E,color:#ffd9d6\nclassDef go fill:#0f2219,stroke:#31D07C,color:#d6ffe8\nclass sup,srv lane" />

What each part is for is on the [recovery](/docs/how-it-works/recovery) page.

## One brake request, end to end [#one-brake-request-end-to-end]

<Mermaid caption="A safety request on QNX: the kernel carries the client's priority to the thread that serves it, and the reply comes straight back." chart="sequenceDiagram\nautonumber\nparticipant B as Brake loop (prio 30)\nparticipant L as libscoreai\nparticipant K as QNX kernel\nparticipant S as score-aip pool thread\nparticipant M as Perception model\nB->>L: scoreai_invoke(session, scan, 10 ms)\nL->>K: TimerTimeout(SEND, REPLY, 10 ms), devctlv(INVOKE)\nK->>S: MsgReceive: the thread now runs at priority 30\nS->>S: access check (invoke), read the input\nS->>M: run, polling aip_should_stop()\nM-->>S: CLEAR / CAUTION / BRAKE\nS-->>K: MsgReplyv(header, output)\nK-->>L: unblocked with the answer\nL-->>B: decision, latency, served_prio = 30\n" />

## The code, by part [#the-code-by-part]

<Files>
<Folder name="include" defaultOpen>
<File name="scoreai.h  (the public C API)" />

<File name="aip_proto.h  (the wire protocol)" />

<File name="aip_blackbox.h  (the black box layout)" />
</Folder>

<Folder name="client">
<File name="scoreai.c  (libscoreai: sessions, reconnect, replay)" />
</Folder>

<Folder name="core" defaultOpen>
<File name="aip_core.c  (connections, sessions, lanes, jobs)" />

<File name="aip_pkg.c  (the package store and lifecycle)" />

<File name="aip_monitor.c  (the operating-domain monitor)" />

<File name="aip_supervise.c, aip_heartbeat.c  (supervisor, alive check)" />

<File name="aip_blackbox.c, aip_metrics.c" />
</Folder>

<Folder name="os/qnx" defaultOpen>
<File name="aip_server_qnx.c  (the resource manager)" />

<File name="aip_platform_qnx.c  (sporadic workers, runmask, abilities)" />

<File name="aip_access_qnx.c  (secpol, the safety ability)" />

<File name="scoreai_transport_qnx.c  (devctlv, TimerTimeout, pulses)" />

<File name="aip_nocode_qnx.c  (-X: no new code)" />
</Folder>

<Folder name="os/linux">
<File name="aip_server_linux.c, scoreai_transport_linux.c  (the same over a socket)" />
</Folder>

<Folder name="backends">
<File name="native MLP, native LLM, ONNX Runtime, stub" />
</Folder>

<Folder name="demo">
<File name="demo_drive.c  (the 42 s drive and the dashboard)" />

<File name="demo_mixed.c, demo_budget.c, demo_restart.c, demo_death.c, ..." />
</Folder>

<Folder name="tools">
<File name="scoreai_cli.c, aipkg.py, kernel_trace.py, compare_results.py, ..." />
</Folder>

<Folder name="models">
<File name="packages/  (signed packages)" />

<File name="deploy.conf  (domains, budgets, rules)" />
</Folder>
</Files>

## QNX and Linux, side by side [#qnx-and-linux-side-by-side]

| | QNX OS 8.0 | Linux (development, CI) |
|---|---|---|
| Transport | resource manager, `devctlv()` | `SOCK_SEQPACKET` UNIX socket |
| Priority of the serving thread | the client's (inherited) | whatever the service thread has |
| QM workers | `SCHED_SPORADIC` budget, runmask | plain threads |
| Deadline delivery | kernel unblock pulse | client `CANCEL` frame |
| Client identity | kernel `_msg_info` | `SO_PEERCRED` |
| Access control | libsecpol, a custom class | the same group rules, emulated |
| Large inputs | `shm_create_handle()` for the service, read-only | memfd sealed against writes |
| Service death notice | `_PULSE_CODE_COIDDEATH` | `POLLHUP` |
| Trace | `trace_logi()` user events in the kernel's trace | none |

The full architecture document, with every rule and its reason, is in [Architecture notes](/docs/project/architecture-notes).