# Recovery (/docs/how-it-works/recovery)

A crash of the AI service must not take the safety function with it. Twinlane plans for four failures: the service dies, it hangs, the safety loop needs to know at once, and afterwards someone needs to know why.

<Story name="crash" caption="Killed mid-drive: the supervisor restarts the service, every app reconnects with its verified models, and the frames in the gap count as CAUTION." />

## A crash: back in milliseconds [#a-crash-back-in-milliseconds]

<Mermaid caption="SIGKILL to the service, 38 s into the drive. Nothing waits for a timeout." chart="sequenceDiagram\nparticipant B as Brake loop\nparticipant L as libscoreai\nparticipant K as QNX kernel\nparticipant W as Supervisor (score-aip -W)\nparticipant S as score-aip\nparticipant N as New score-aip\nNote over S: SIGKILL\nK->>K: remove /dev/score/aip,<br/>fail pending messages with ESRCH\nK->>W: SIGCHLD wakes sigtimedwait()\nB->>L: invoke\nL-->>B: SCOREAI_EUNAVAIL at once: run the fail-safe (CAUTION)\nW->>N: posix_spawnp() with the same arguments\nN->>N: open the store, read the dead one's black box,<br/>resmgr_attach(/dev/score/aip), first heartbeat\nB->>L: invoke\nL->>N: reconnect, HELLO, replay every load<br/>(signature and hashes checked again)\nN-->>B: the decision; the same session handle\n" />

- **The supervisor.** `score-aip -W` serves nothing itself. It starts the service as a child and sleeps in `sigtimedwait()` with SIGCHLD blocked, so a death wakes it at once. A service that was serving is restarted immediately. A crash storm is slowed: from the fifth restart within 10 s each start waits 500 ms, so a request that kills the service cannot turn the supervisor into a CPU hog.
- **What QNX does.** When a resource manager dies, the kernel removes its pathnames and fails its clients' pending messages with `ESRCH`; later calls fail with `EBADF`. The restarted service attaches `/dev/score/aip` again as soon as it is up.
- **The client library.** Each session remembers the load that made it. A call that finds the service gone returns `SCOREAI_EUNAVAIL` at once; the next call reopens the service, says HELLO, and replays the loads, so the session handles the app holds stay valid. The library never waits or retries by itself: what to do in the gap is the app's decision, and for perception that is the fail-safe.
- **The store.** Every change to it is an atomic rename, so it survives any crash.

<Stats items={[["drive.outage","drive: perception back after SIGKILL",{"digits":1,"unit":" ms"}],["drive.unavail","frames ran the fail-safe meanwhile"],["r.restart.outage_ms","demo_restart at 200 Hz: back after SIGKILL",{"digits":1,"unit":" ms"}],["r.restart.ok_after","of 40 requests after the restart succeeded"]]} />

## A hang: worse than a crash, caught too [#a-hang-worse-than-a-crash-caught-too]

A service that hangs is worse than one that dies. `waitpid()` never fires, and on QNX its clients stay blocked even past their deadlines: the resource manager's channel has `_NTO_CHF_UNBLOCK`, so the kernel waits for the server to answer the unblock pulse. Only the server's death releases them.

<Mermaid caption="The heartbeat: a frozen or deadlocked service stops beating, and the supervisor replaces it." chart="stateDiagram-v2\n[*] --> Starting: posix_spawnp()\nStarting --> Serving: first beat (endpoint attached)\nStarting --> Backoff: dies or no beat within SCOREAI_START_MS\nBackoff --> Starting: growing pause, give up after 5\nServing --> Serving: beat every 50 ms (core lock free)\nServing --> Killed: no beat for 500 ms (stopped or deadlocked)\nServing --> Restart: dies (SIGCHLD)\nKilled --> Restart: SIGKILL releases every blocked client\nRestart --> Starting: at once (500 ms apart in a crash storm)\nclassDef bad fill:#2a1416,stroke:#FF5A4E,color:#ffd9d6\nclassDef good fill:#0f2219,stroke:#31D07C,color:#d6ffe8\nclass Killed bad\nclass Serving good\n" />

- Before starting the service, the supervisor creates a small shared-memory object (`/scoreai-hb-<pid>`) and names it in `SCOREAI_HEARTBEAT`.
- Once its endpoint is up, the service beats every 50 ms, but only if it can take the core's lock with `pthread_mutex_trylock()`. A lock busy for 200 ms means a deadlock (inference runs outside it), so the beat stops. A stopped process stops beating anyway.
- After `SCOREAI_HANG_MS` (500 ms) without a beat, the supervisor kills the service with SIGKILL and starts a new one.

```text title="the next instance, after a frozen one (status_restarted.txt)"
Supervisor:   restarts the service at once if it dies, kills and restarts it if it hangs or never comes up, slows a crash storm (3 restarts so far)
Last crash:   pid 1450004 (v0.6.22) died after 0.3 s, hung, no heartbeat for 518 ms; nothing in flight; last event 536.8 ms before this start
```

On QNX the same session answered again <Num of="qnx.hang" digits={0} unit=" ms" /> after `scoreai freeze` stopped the service (Linux: <Num of="linux.hang" digits={0} unit=" ms" />). A safety loop that must never stall even that long sends with `scoreai_invoke_async()` and runs its fail-safe on its own timer.

## Knowing the moment the service dies [#knowing-the-moment-the-service-dies]

A loop that finds out about a dead service only when its next call fails can lose a whole period. On QNX it can be told at once: a channel created with `_NTO_CHF_COID_DISCONNECT` gets a `_PULSE_CODE_COIDDEATH` pulse for each connection whose server channel is destroyed, with the connection ID as its value. `scoreai_connection_fd()` gives the library's connection ID to match it against.

```text title="demo_death on QNX OS 8.0 (death.txt)"
killed the service (pid 1454100) between two 20 ms ticks; the loop was told by a _PULSE_CODE_COIDDEATH pulse 0.171 ms later, naming the library's own connection
perception answered again 42.8 ms after the kill; 1 tick ran the fail-safe meanwhile
```

Told in <Num of="qnx.death" digits={3} unit=" ms" /> on QNX, by the kernel. Linux learns the same from `POLLHUP` on the socket, in <Num of="linux.death" digits={3} unit=" ms" />.

## The black box [#the-black-box]

The new instance says what the old one was doing when it died, the way an event data recorder does for a car.

- **Where.** A named shared-memory object per endpoint (`/dev/shmem/scoreai-bb_dev_score_aip` on QNX), mode 0600: a header (writer pid, version, start time, clean-exit flag) and a ring of the last 64 events. Session opened, request started with the priority it runs at, request ended with its status and time, safety load refused, input leaving or re-entering its model's trained domain.
- **Written without a lock.** A request thread claims a slot with one atomic add, writes the entry, then publishes it by storing its sequence number last. A reader copies an entry only if its sequence number reads the same before and after.
- **It outlives the process.** An orderly stop sets the clean-exit flag. If the last writer is dead and never set it, the next instance writes a post-mortem file and keeps a one-line summary for the status.

```text title="a post-mortem from the QNX run (scoreai-postmortem-806933.txt)"
score-aip black box of pid 806933 (v0.6.22), up 87.162 s, killed by signal 9
pid 806933 (v0.6.22) died after 87.2 s, killed by signal 9; in flight: planner for pid 1179672; last event 86.1 ms before this start

last 64 events, times relative to the last one:
 -467.641 ms  start   perception        pid 1179672  session 40    safety  prio 30
 -467.555 ms  end     perception        pid 1179672  session 40    safety  ok  78 us
 -447.689 ms  start   perception        pid 1179672  session 40    safety  prio 30
 -447.528 ms  end     perception        pid 1179672  session 40    safety  ok  150 us
```

`scoreai blackbox` reads the ring live, while the service runs or after it died and before the next start.