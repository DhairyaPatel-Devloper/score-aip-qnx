# Architecture notes (/docs/project/architecture-notes)

score-aip is one process, `score-aip`, that owns every AI model on the
machine. Applications link `libscoreai` and talk to it through the
operating system's IPC: QNX message passing on the target, a UNIX socket on a
Linux development host. The same core, runtimes, packages and API run on both;
only the transport and the platform hooks differ, and those differences are
the point of the QNX build.

```
 perception (prio 30)   planner (prio 10)   assistants   scoreai CLI
        |                      |                 |             |
        +---------- libscoreai: scoreai_load / invoke / pkg_* ---+
                               |
              QNX: devctlv() on /dev/score/aip  (message passing)
              Linux: SOCK_SEQPACKET socket      (development, CI)
                               |
  score-aip  +-----------------v------------------------------------+
             | transport   os/qnx/aip_server_qnx.c  (resmgr)        |
             |             os/linux/aip_server_linux.c              |
             | access      secpol class "scoreai": load invoke      |
             |             lifecycle admin                          |
             +------------------------------------------------------+
             | core        connections, sessions, models, jobs      |
             |  safety     inline in the receiving thread           |
             |  QM         queue -> SCHED_SPORADIC workers          |
             | packages    store: register verify activate rollback |
             | metrics     p50/p99 per model, trace events          |
             +------------------------------------------------------+
             | runtimes    stub | native MLP | native tiny Llama    |
             +------------------------------------------------------+
```

## Criticality domains [#criticality-domains]

Each package is assigned a domain by the deployment configuration
(`models/deploy.conf`), not by the package itself. Scheduling is an
integration decision, and the S-CORE package draft keeps it out of the
manifest too.

| | Safety domain | QM domain |
|---|---|---|
| Example | perception classifier | LLM co-pilot planner |
| Where it runs | inline, in the resource manager thread that received the request | on budgeted QM worker threads, optionally confined to chosen CPUs (`-Q cpu=1`: a `ThreadCtl(_NTO_TCTL_RUNMASK)` runmask on QNX) |
| At what priority | the client's (QNX message-driven priority inheritance) | `SCHED_SPORADIC`: hi priority for a budget per period, then low priority |
| Reply | when the handler finishes | deferred: `_RESMGR_NOREPLY`, later `MsgReplyv()` |
| Queueing | none | ordered by client priority, then deadline |
| At the deadline | stopped at the next safe point, `ETIMEOUT` | the same, or a partial result if the caller allows it |

A safety request never waits behind an LLM generation: no queue, no shared
worker, and on QNX the thread serving it runs at the priority of the thread
that asked.

## A safety request on QNX [#a-safety-request-on-qnx]

```
client thread (prio 30)              kernel                  score-aip pool thread
 TimerTimeout(SEND|REPLY, 10 ms)
 devctlv(AIP_CMD_INVOKE) ---------> MsgSendv ------------> MsgReceive (runs at prio 30)
                                                           qnx_devctl()
                                                             iofunc_attr_unlock()
                                                             aip_access_check(invoke)
                                                             do_invoke()
                                                               resmgr_msgread(input)
                                                               aip_core_submit()
                                                                 runtime: polls aip_should_stop()
                                                               MsgReplyv(header, output)
 <---------------------------------------------------------
```

The thread pool (`thread_pool_create`, 2 to 16 threads) matters: while one
thread runs an inference, another must be free to receive the unblock pulse
that stops it. v0.1 had a single thread and its deadlines took 2.2 s instead
of 200 ms.

## A QM request on QNX [#a-qm-request-on-qnx]

`aip_core_submit()` queues the job and returns `AIP_SUBMIT_QUEUED`;
`do_invoke()` returns `_RESMGR_NOREPLY` and the pool thread goes back to
`MsgReceive()`. The client stays reply-blocked. A QM worker
(`aip_platform_start_qm_worker()`, `SCHED_SPORADIC`) takes the job, runs it and
calls `qm_complete()`, which replies with `MsgReplyv()` and frees the job.

The worker's budget is a guarantee and a cap at once. `demo_budget` measures
it with the per-thread CPU clocks: with nothing else running the planner uses
a whole core (after its 20 ms per 100 ms it only drops to priority 2); with a
priority-5 hog on every CPU it should get about 20% of a core, because the
hogs cannot preempt it at priority 10 and it cannot run below them at 2.

## Deadlines, in three layers [#deadlines-in-three-layers]

1. **Client.** `aipc_call()` arms `TimerTimeout(CLOCK_MONOTONIC,
   _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, SIGEV_UNBLOCK)` for the
   `MsgSendv()` inside `devctlv()`. If it fires before the service has
   received the request, the kernel unblocks the client with `ETIMEDOUT`: the
   request never ran.
2. **Kernel unblock pulse.** If it fires after, the resmgr channel's
   `_NTO_CHF_UNBLOCK` keeps the client blocked and sends the service a pulse.
   `qnx_unblock()` confirms with `MsgInfo()` that `_NTO_MI_UNBLOCK_REQ` is
   set and calls `aip_core_cancel(rcvid, AIP_STOP_DEADLINE)`. A queued job
   completes at once with `ETIMEOUT`. A running job gets its cancel flag set
   and its runtime interrupted; it stops at its next safe point (per layer,
   per token) and its own thread replies, with the tokens produced so far if
   the caller set `SCOREAI_F_PARTIAL_OK`.
3. **Core.** The absolute deadline also travels in the request, and
   `aip_should_stop()` checks it. That covers the short window between
   `MsgReceive()` and `aip_core_submit()`, when there is no job to cancel yet.

On Linux, layer 2 is a `CANCEL` frame the client sends when its own timer
expires; the service answers the same way.

### Two rules for deferred replies [#two-rules-for-deferred-replies]

QNX gives a client thread the same receive ID (`rcvid`) for its next request
once the previous one is answered. With deferred replies, two rules keep that
safe:

1. **Only the thread that owns a job replies to its rcvid.** `qnx_unblock()`
   never falls back to `iofunc_unblock_default()`. That default answers
   `EINTR`, which would let the client send its next request, probably with
   the same rcvid, while our worker still holds the old one and would answer
   the wrong request.
2. **A job leaves the core's active list before its reply is sent**
   (`job_complete_bookkeeping_locked()` runs before `complete()`). An unblock
   pulse for a reused rcvid can never cancel a job that is already answered.

## Concurrency inside the service [#concurrency-inside-the-service]

- **Attribute lock.** The resmgr layer locks the device's attribute structure
  around each handler, and all clients share one. `qnx_devctl()` unlocks it
  for the duration of the request, so a long inference cannot serialise
  every client (a v0.1 bug).
- **Open files and connections.** A core connection is created on an OCB's
  first devctl and closed in `close_ocb`. Handlers run concurrently with the
  attribute unlocked, so `close_ocb` can race a running handler on the same
  OCB. The OCB map counts users, and whichever side leaves last closes the
  connection.
- **Core.** One mutex protects connections, sessions, models, the QM queue
  and the active job list. Runtimes run outside it. Connections are
  refcounted, so a job in flight keeps its connection alive after the client
  is gone. `aip_conn_close()` frees idle sessions, completes queued jobs with
  `ECANCEL` and tells running ones to stop.
- **Never through the devctl buffer.** Requests are read with
  `resmgr_msgread()` into our own memory, and replies are written from our
  own iovs. `msg->i` and `msg->o` overlay each other, and v0.1 lost data by
  writing into one while reading the other.

## Asynchronous requests (QNX) [#asynchronous-requests-qnx]

A QNX application is often one thread blocked in `MsgReceive()` on its own
channel, woken by timers, pulses and messages. `scoreai_invoke_async()` fits
that shape: the call returns a ticket at once, and the end of the request
arrives as a pulse on the application's channel.

- **Secure event.** The library calls `MsgRegisterEvent()` with the
  application's `struct sigevent` and the service connection (a file
  descriptor is a connection ID). The kernel replaces the event with a
  handle that only the server behind that connection may deliver.
- **Ticket in the pulse.** If the event is updateable
  (`SIGEV_MAKE_UPDATEABLE`), the service puts the ticket in its value, so the
  application knows which request ended without asking.
- **Server side.** `do_invoke_async()` queues the job and replies to the
  request at once with the ticket. When the job ends, `async_finish()` stores
  the result for that connection and calls `MsgDeliverEvent()` with the
  request's saved rcvid, which now only names the client. Async jobs get
  cancellation keys that can never be an rcvid, because the client's next
  message may reuse it. Results wait in a per-connection sink with counted
  references (the connection and each running job), so a job that ends
  after its client closed frees its result and touches nothing freed.
- **Collect.** `scoreai_collect()` hands each result over once
  (`SCOREAI_EBUSY` until it has finished) and releases the registered event.
- **Keeping priorities straight.** A pulse carries a priority, and receiving
  it normally moves the receiving thread to that priority. `demo_async`
  creates its channel with `_NTO_CHF_FIXED_PRIORITY`, so a pulse from an LLM
  worker that has spent its budget (priority 2) cannot drag the priority-30
  safety loop down; the demo checks every safety request still ran at 30.

## Crash recovery [#crash-recovery]

A crash of the service must not take the safety function with it.

- **Supervisor.** `score-aip -W` does not serve anything itself: it starts
  the service as a child (`posix_spawnp()` with the same arguments minus
  `-W`), waits for it, and starts it again when it dies from a signal or a
  non-zero exit. A clean exit or SIGTERM ends both. A service that keeps
  failing during start-up, which means dying before its first heartbeat
  (it beats once its endpoint is up), is retried with a growing pause and
  then given up on; one that was serving is restarted at once, however
  soon it died, unless it is storming: from the fifth restart within 10 s
  each start waits 500 ms (a request that kills the service, retried at
  once, cannot make the supervisor a CPU hog: 14 restarts in a 5 s crash
  loop instead of 490). A service that does start is never given up on. The child learns from its environment that it is
  supervised and how often it was restarted, and status says so.
- **What QNX does for us.** When a resource manager dies, the kernel removes
  its pathnames and fails the messages its clients have pending with
  `ESRCH`; later calls on their connections fail with `EBADF`. Nothing waits
  for a timeout, and the restarted service attaches `/dev/score/aip` again
  as soon as it is up.
- **Client library.** Each session remembers the load request that made it.
  A call that finds the service gone returns `SCOREAI_EUNAVAIL` at once; the
  next call reopens the service and replays the loads, so the session
  handles the application holds stay valid. Models load again from the
  verified store (signature and hashes checked again). The library never
  waits or retries by itself: what to do during the gap is the application's
  decision, and for perception that is the fail-safe (a frame with no answer
  counts as CAUTION).
- **State.** The store survives because every change to it is an atomic
  rename; requests in flight at the moment of the crash are lost and their
  callers get `SCOREAI_EUNAVAIL`.

`demo_restart` measures the gap at 200 Hz; the drive scenario's crash test
(`demo_drive -K 38`) shows it in the dashboard.

### Hangs: alive supervision [#hangs-alive-supervision]

A service that hangs is worse than one that dies. `waitpid()` never fires,
and on QNX its clients stay blocked: a client whose `TimerTimeout()` fires
while it is reply-blocked waits for the server to answer the unblock pulse
(the resource manager's channel has `_NTO_CHF_UNBLOCK`), so a frozen server
keeps it blocked. Only the server's death releases it.

So the supervisor also checks that the service is alive:

- Before starting the service it creates a small shared-memory object
  (`/scoreai-hb-<supervisor pid>`) and names it in `SCOREAI_HEARTBEAT`.
- Once its endpoint is up (after `listen()` on Linux, after
  `resmgr_attach()` of `/dev/score/aip` on QNX), the service maps it and a
  thread beats every 50 ms: it stores the time if
  the core's lock can be taken (`pthread_mutex_trylock()`, which never
  waits). A lock that stays busy for 200 ms means a deadlock, because a
  request thread never holds it for long (inference runs outside it), so the
  thread stops beating. A stopped or stuck process stops beating anyway.
- The supervisor sleeps in `sigtimedwait()` with SIGCHLD blocked, so a
  death wakes it at once (a crash is restarted in about 5 ms on Linux,
  `tools/measure_restart.sh`), and every 50 ms it reads the beat.
  (Up to 0.6.2 it polled `waitpid()` every 50 ms, which put up to 50 ms on
  every restart.) When the beat is older than the hang limit (`SCOREAI_HANG_MS`, default 500 ms;
  0 turns the check off) it kills the service with SIGKILL (which also ends a
  stopped process) and starts a new one. Death releases every blocked
  client at once, and the black box of the next instance says
  `hung, no heartbeat for N ms`.
- Only a service that never beat counts as a start-up failure: a hang
  kill always follows beats, and a crash after the first beat is a crash.
  Up to 0.6.2 any death within a second of the spawn counted, so five
  quick crashes of a service that started fine every time made the
  supervisor give up on it.

### Knowing the moment the service dies [#knowing-the-moment-the-service-dies]

A loop that finds out about a dead service only when its next call fails
can lose a whole period. On QNX a client can be told at once: a channel
created with `_NTO_CHF_COID_DISCONNECT` gets a `_PULSE_CODE_COIDDEATH` pulse
for each of the process's connections whose server channel is destroyed,
with the connection ID as the value. `scoreai_connection_fd()` gives the
library's connection ID to match it against (Linux: the socket, which
`poll()` reports with `POLLHUP`). `demo_death` runs a 50 Hz perception loop
that waits for its next tick in `MsgReceivePulse()` on such a channel,
kills the service between two ticks and checks that the pulse arrives
before the next tick is due and names the library's connection. Linux
reference: told within 2 ms by `POLLHUP`, answering again after 40 ms.

`scoreai freeze` stops the service with SIGSTOP to show it; `demo_restart`
freezes the service after its crash test and checks that the same session
answers again (Linux: about 0.55 s with the 500 ms limit). A service that
hangs during start-up never beats, so the beat's age says nothing; the
supervisor kills one that has not beaten `SCOREAI_START_MS` (default 10 s,
0 = off) after its spawn, and counts it as a start-up failure: retried
with the growing pause, given up on after five (end-to-end test: a service
blocked opening its `deploy.conf`).

What the heartbeat bounds is how long a frozen server can hold a client, not
whether it holds it: a synchronous call waits until the supervisor has
replaced the server (the hang limit plus up to one 50 ms check). A safety loop that
must never stall sends with `scoreai_invoke_async()` (on QNX the answer
arrives as a pulse, see "Asynchronous requests") and runs its fail-safe on
its own timer. A lower `SCOREAI_HANG_MS` shortens the wait at the price of
restarts when a loaded system delays the beat thread.

### Black box [#black-box]

The new instance should also say what the old one was doing when it died,
the way an event data recorder does for a car.

- **Where.** A named shared-memory object per endpoint (`/scoreai-bb` plus
  the endpoint, e.g. `/dev/shmem/scoreai-bb_dev_score_aip` on QNX), mode
  0600, holding a header (writer pid, version, start time, clean-exit flag)
  and a ring of the last 64 events: session opened, request started (with
  the priority it runs at), request ended (status, time in the runtime),
  session closed, safety load refused, and each time a session's input
  crosses its model's trained domain (out, with the monitor's flags and
  novelty, and back in), so a post-mortem shows whether the model was
  answering outside its training before the service died. Layout: `include/aip_blackbox.h`.
- **Writing without a lock.** A request thread claims a slot with one
  atomic add on the head counter, writes the entry, then publishes it by
  storing its sequence number last (release order). A reader copies an
  entry only if its sequence number reads the same before and after, so it
  never sees half-written entries. Recording costs a few stores per request.
- **The object outlives the process.** At start-up the service opens it.
  An orderly stop sets the clean-exit flag on the way out (Linux after its
  accept loop, QNX in its SIGTERM handler: one store, async-signal-safe).
  If the last writer is dead and never set it, the service writes a
  post-mortem (`/tmp/scoreai-postmortem-<pid>.txt`, or
  `$SCOREAI_POSTMORTEM_DIR`: every event, timed against the last one) and
  logs it. It keeps a one-line summary for status: pid, version, how long
  it ran, how it died and what was in flight; the log and the file get
  all of it, the 128-byte status field as many whole words as fit. The supervisor knows how it died from `waitpid()` and passes it
  on in `SCOREAI_LAST_EXIT`. If the last writer is still alive (a second
  instance on the same endpoint), the newcomer does not record.
- **Reading it live.** `scoreai blackbox` maps the object read-only and
  prints the ring: while the service runs, or after it died and before the
  next start.

## The safety lane and the ability lockdown (QNX) [#the-safety-lane-and-the-ability-lockdown-qnx]

Two uses of QNX abilities, one for the clients and one for the service
itself.

**Who may open a safety model.** Safety-domain models run inline at the
caller's priority and have a fixed number of sessions. A QM client that
opened one could take its sessions or hold its runtime while the brake loop
waits, which is interference from QM software into the safety path. The
`load` permission says nothing about criticality, so the service adds a
second check for safety-domain loads only:

1. At start-up it creates the custom ability `scoreai/safety` with
   `procmgr_ability_create(name, PROCMGR_ADN_ROOT)`: root processes hold it
   by default, others only if a security policy grants it or a parent keeps
   it for them across `setuid()` (`procmgr_ability()` with
   `PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW` first, the documented pattern).
2. For a load whose deployment rule says `safety`
   (`aip_core_domain_of()`), it calls `ConnectClientInfoAble()` on the
   message's `scoid` with that ability. The kernel answers from what it
   keeps for the sending process; the client sends nothing the service
   would have to believe. An error fails closed.
3. A refusal is `SCOREAI_EDENIED`. It is logged with the client's pid,
   counted as a denial and written to the black box.

On Linux, `SECPOL_scoreai_safety_GID` names a group required on top of
`load`. `demo_safety_gate` shows the QNX behaviour: a child process denies
itself the ability and locks it, as a launcher would before starting an app
that was never granted it. It is refused perception, still opens the QM
planner, and trying to allow the ability again changes nothing.

**What the service gives up.** Start-up needs privilege: attaching paths,
creating the ability, starting sporadic workers. The running service needs
almost none. Right after the paths are attached it makes one
`procmgr_ability()` call that denies 30 abilities for root and non-root and
locks them (`PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK`): spawn, fork, set
uid/gid/type, physical memory, I/O privileges, interrupts, path space,
creating abilities, enabling privileged ones, debugging or reading other
processes, reboot, clock, mounting, chroot and others. Kept on purpose:
`priority`, because priority inheritance must still boost a serving thread
above the unprivileged limit when a high-priority client calls, plus
peer memory, signals and public channels, which shared-memory handles and
event delivery may involve. If the call fails the service logs it and keeps
running; status reports how many abilities are locked.

**No new code after start-up (`-X`).** Runtimes open their libraries when
the service lists them, just before the lockdown, so once it serves the
service needs no new executable code at all. `-X` then also denies and
locks `prot_exec` (mapping a file as code, which `dlopen()` does) and
`prot_write_and_exec` (any other executable mapping or `mprotect()`), both
unprivileged abilities a process holds by default (QNX 8.0 Abilities
Reference). A hijacked service can then bring no code of its own: no
library, no executable memory, and, with spawn and fork already gone, no
other program. The status file shows a `code:` line and 32 locked
abilities. If the call fails the service exits instead of serving without
what was asked for. The Linux build gets the same rule from a seccomp
filter on every thread (`os/linux/aip_nocode_linux.c`), which is how CI
tests it (`tests/test_nocode.c`). A request pays nothing for it: on QNX
abilities are checked when memory is mapped, and on Linux, where the filter
runs on every system call, alternating runs with and without it differ by
less than their own spread (`results/linux-20261213/nocode-0.6.11.txt`). It is off by default until a QNX run has
shown it in the field (`nocode.txt`).

## Model packages and the store [#model-packages-and-the-store]

Packages follow the S-CORE draft schema (vendored in
`third_party/score_model_package`). A package directory holds
`manifest.json`, `manifest.sig` (Ed25519 over the exact manifest bytes), the
model files and an AI bill of materials. The service keeps its own store:

```
<store>/<name>/<version>/      copy of the package, published by rename()
<store>/<name>/<version>/.verified   written by verify: key id, aggregate hash
<store>/<name>/<version>/.lkg        written by approve: last-known-good
<store>/<name>/ACTIVE                the active version (atomic write)
<store>/<name>/HISTORY               activation history
```

| Operation | What it checks |
|---|---|
| register | schema, sorted unique paths, no traversal; same name and version with other bytes is `IDENTITY_CONFLICT`; staged in `.staging.*`, published by `rename()` |
| verify | signature by a trusted key, every file's SHA-256, the aggregate hash, the BOM is a listed file, runtime constraint met; writes `.verified` |
| activate | requires `.verified`, re-verifies, passes the timing admission if the deployment config sets a budget (below), writes `ACTIVE` and `HISTORY` atomically |
| approve | marks a verified version last-known-good |
| rollback | newest approved, verified predecessor; refuses to go below the signed `rollback.min_version` (`ROLLBACK_FORBIDDEN`) |
| remove | refuses the active version and the version a rollback would select now (`VERSION_IN_USE`); keeps a removed version's aggregate hash, so register accepts that name and version again only with the same bytes; leaves the store by `rename()` before the files are deleted, and an interrupted removal finishes when the store opens (upstream finding F6) |
| shadow | runs a verified version that is not active on copies of the active version's requests and compares (below); with `shadow_frames=N` in the deployment rule, activate refuses another version (`SHADOW_PENDING`) until it has been compared on N frames |
| load | resolves name + constraint (`*`, `=`, `>=`, `^`) to the active version and returns its verified bytes |

### Timing admission [#timing-admission]

A signature says who made a model, not whether it is fast enough for the
computer it lands on. A perception network that takes 8 ms where the
frame allows 2 would miss deadlines from its first frame. So a deployment
rule can give a model a time budget (`budget_us`, models/deploy.conf), and
activating a version of it first runs it here:

- the verified bytes of that exact version (active or not) are loaded into
  a separate model instance;
- 3 warm-up runs, then up to 300 timed runs on a zero input of the size the
  manifest declares, stopping after 1 s but never before 20 runs, and
  stopping at 20 when the median is already over the budget;
- if the p99 run time is over the budget, activation is refused with
  `BUDGET_EXCEEDED` (a score-aip extension of the PR #19 error set) and the
  active version stays; the reply's detail says what was measured.

It runs in the calling thread, outside the core lock, so it cannot stall
other requests or the heartbeat. A budget that cannot be checked (the input
size is not fixed) fails closed. A refused version is never in `HISTORY`,
so no rollback can reach it, and `scoreai pkg install` approves only after
a successful activation. Budgets belong to the integrator, like domains
(the package draft keeps scheduling out of the package), and they are only
true for the computer they were set for: the same model can pass on one ECU
and fail on a slower one. On this repository's reference machine,
perception 1.0.0 is admitted at a p99 of about 30 us of its 2 ms budget and
`perception-xl`, an 8.5-million-parameter network made by
`tools/make_xl_package.py` for the purpose, is refused at 8 to 16 ms.

### Shadow mode: a new version proves itself on the car's own inputs [#shadow-mode-a-new-version-proves-itself-on-the-cars-own-inputs]

A signature says who built a model and the timing admission says it is fast
enough. Neither says it gives the right answers on the inputs this car
sees. A shadow run does: `scoreai pkg shadow perception 1.1.0` loads the
verified 1.1.0 next to the active 1.0.0, and from then on

- every request 1.0.0 answers is copied when it is complete (input, output
  and the deadline its client gave it) into a queue of 32 frames, so the
  requester never waits for the shadow; a full queue drops the copy and
  counts it;
- a QM worker runs the copy on 1.1.0, with the time the client had given
  1.0.0, and never sends the answer anywhere: it is compared with 1.0.0's.
  Outputs of up to 8 float32 scores are compared by their largest score
  (which class each picked), in a matrix of 1.0.0's class by 1.1.0's, with
  the largest score difference; other outputs byte for byte;
- shadow frames run between real QM requests, in slices of 2 ms at most
  (at least one frame), so a QM lane that never empties neither starves the
  shadow nor waits long for it. On QNX that is inside the workers'
  `SCHED_SPORADIC` budget, like every QM request.

`scoreai pkg shadow perception` shows the report; `-` stops it, and so does
activating the version. The integrator can make it a rule: `shadow_frames=500`
in the deployment config refuses to activate another version of that model
until it has been compared on 500 frames beside the version now active
(`SHADOW_PENDING`, with the count in the reply). The first version of a
model and a rollback are never held back. The shadow lives in the
service's memory: a restart ends it, and the frames are gathered again.
At most four shadows run at once.

In our 42 s reference drive (`demo_drive -S 1.1.0`), perception 1.1.0
compared 1,850 scans beside 1.0.0 before the crash test, dropped none, and
agreed on 87.6%; it most often said CAUTION where 1.0.0 said CLEAR, at
the low speeds it was retrained for. The drive's perception deadlines held
(`results/linux-20261213/drive-shadow-0.6.18.txt`).

### The operating domain: is this input like the training data? [#the-operating-domain-is-this-input-like-the-training-data]

A neural network answers every input with the same confidence, including
inputs unlike anything it was trained on. The perception model was trained
on ego speeds of 3 to 35 m/s; at 38.6 m/s it calls an obstacle that needs
BRAKE "CLEAR", and nothing in its answer tells. So a package may carry what
its model was trained on, `monitor/domain.aipm` (AIPM v1, docs/FORMATS.md),
listed and hashed in the signed manifest like the model:

- the trained bounds of every input: the smallest and largest value in the
  training data, per element, widened by 0.25% of the span; groups name the
  elements for messages and may say that 0 means "no reading" (a range beam
  with no return), which is then not checked;
- optionally a novelty network: an autoencoder trained on the same data to
  reconstruct its standardised input, in AIPW v1 and run by the native MLP
  runtime; the mean squared error over the readings divided by the 99.9th
  percentile on the training data is the novelty score, above 1 means
  unlike the training data.

`core/aip_monitor.c` parses it at load (every field validated; the network's
sizes confirmed by running it once; a monitor that does not fit the model's
float32 input stops the load) and gives each session its own state, so no
lock is taken per request. Each request to a monitored model is copied into
that state, checked, and the model runs on the copy: it sees exactly the
bytes that were checked, even when the input came in shared memory. The
reply carries `AIP_MON_*` flags, the novelty score and a detail naming the
first value outside (`ego_speed 38.62 m/s above the trained 35.08`). What
happens next is the integrator's choice, per request or per model:

| | the model runs | the client gets |
|---|---|---|
| default (report) | yes | the answer and the verdict |
| `SCOREAI_F_IN_DOMAIN` on the request | no, if outside | `SCOREAI_EDOMAIN` and the detail |
| `monitor=enforce` in the deployment rule | no, if outside, for every client | `SCOREAI_EDOMAIN` and the detail |

The service counts per model what it checked, flagged and refused, with the
latest detail (`scoreai models`, the QNX status file); a refusal is in the
black box. The monitor is a 65-element bounds pass and a 10,000-weight
network: 4.7 us per input on the reference machine (best of 5 x 20,000
checks), next to the model's 15 to 20 us. The timing admission (0.6.1 on)
times the monitor and the model together, as every request runs them.
Verification (0.6.1 on) parses the monitor against the manifest's input, so
a signed monitor that does not fit is refused with `INVALID_PACKAGE` before
the package can be activated, not at its first load.
`tools/aipkg.py domain <package>` prints the trained domain.

`tools/train/fit_monitor.py` fits it on the model's own training stream and
measures it with the real model on conditions the model never saw
(models/src/perception-1.0.0/monitor.json): out-of-range speeds are caught
every time, wider roads 96.4% of the time, spray 31.5%, with 0.1% false
alarms on held-out training data. Tunnel walls are not caught: every value
is inside its range and the network reconstructs walls well, although the
model is wrong on 62% of those scans. Five other detectors did no better
(at most 6.6%); that gap needs an explicit road-geometry attribute.

The drive scenario showed why the verdict has to reach the decision: 42% of
its frames are below the trained speeds (the car slows and stops behind
obstacles), and at 23 s it crawled at 2.4 m/s towards a pedestrian 13 m
ahead on a CLEAR from that untrained regime. Now, outside the domain, a
CLEAR is not used alone: the car moves only if a fixed rule on the scan
finds no return in its lane within 20 m (`lane_clear()` in demo_drive.c),
and the dashboard says so. CAUTION and BRAKE are followed as given.

The fix for such a gap goes through the lifecycle like any model change:
perception 1.1.0 (0.6.2) is trained on 0 to 35 m/s, carries its own
monitor, and is installed as a signed package. Verification checks its
monitor, activation times model and monitor against the budget, and a
rollback returns 1.0.0. At creeping speeds it misses 8.5% of brakes where
1.0.0 missed 28%, with no loss at normal speeds; `demo_odd -P` shows the
same creeping scan flagged by 1.0.0, inside 1.1.0's domain and answered
right, and flagged again after the rollback.

Signed models stay resident after their last session closes, so the next
load does not re-read and re-hash them. Loading another version of the same
package evicts the old one. Developer-mode models (unsigned, raw backend
paths, service started with `-D`, `admin` permission) are freed with their
last session.

## Runtimes [#runtimes]

A runtime (`core/aip_backend.h`) loads a model from verified bytes, creates
per-session state and runs `invoke()` with a context that carries the
deadline and a cancel flag. It must poll `aip_should_stop()` at safe points.
Runtimes are compiled in, chosen with `make BACKENDS=...` (S-CORE
`static_backend`): `aip-stub` for tests, `aip-native-mlp` (AIPW v1),
`aip-native-llm` (AIPL v1, after llama2.c) and `onnxruntime` (ONNX models,
QM only). Formats: [FORMATS.md](/docs/project/formats).

### ONNX Runtime, for QM models [#onnx-runtime-for-qm-models]

S-CORE's feature request names ONNX Runtime for non-safety work, and QNX
lists it among the inference runtimes ported to QNX. `backends/backend_onnx.c`
runs a model with one float32 input and one float32 output through ONNX
Runtime's C API. Shapes must be fixed, except a dynamic first (batch)
dimension, as models exported from PyTorch have, which is served as a batch
of one because a request carries one sample. Each rule has a reason:

| Rule | Why |
|---|---|
| Compiled against the C API header of ONNX Runtime 1.14 (`third_party/onnxruntime`) | The compiler allows only what C API 14 has, so any ONNX Runtime from 1.14 on runs it, QNX's port included |
| The library is opened with `dlopen()` at start-up: `SCOREAI_ORT_LIB`, else `libonnxruntime.so.1` or `.so` on the loader path. A library named in the variable that fails is not replaced by another | Nothing from ONNX Runtime is needed to build. On QNX the service opens it before the lockdown, so loading never depends on the abilities left after start-up. No package or client can choose the library |
| No library, or one without C API 14: the runtime is listed "unavailable" and ONNX packages fail verification (`RUNTIME_INCOMPATIBLE`) | A missing QM runtime never stops the safety model or any other |
| The model goes in as the verified bytes (`CreateSessionFromArray`), never as a path | What ONNX Runtime runs is what was hashed, and a model cannot reach files in the store through external-data references |
| One intra-op thread, one inter-op thread, sequential execution, no spinning | Inference runs on the QM worker thread that took the request, under its `SCHED_SPORADIC` budget. ONNX Runtime starts no threads of its own that would compete with the safety lane at a priority nobody chose. Checked with ONNX Runtime 1.29.1: the service has 2 threads without the library, 2 with it, 2 after every run |
| `interrupt()` calls `RunOptionsSetTerminate()` | Cancel, the client's deadline (QNX unblock pulse, Linux CANCEL) and client death stop a run in progress. A run past a 100 ms deadline is answered after 103 ms (`tests/e2e_onnx.sh`); with ONNX Runtime 1.29.1, a Loop that would run for 48 minutes is stopped inside it, answer after 104 ms (`tests/ort_real.sh`) |
| The input is copied into a session buffer, the output tensor is bound to another, and `model_load()` runs one warm-up inference, outside the core lock | The client may still be writing a shared-memory input; the arena reaches its working size before the first request; creating a session, which the core does under its lock, runs nothing |
| `qm_only`: activation and load refuse the runtime when the deployment config puts the package in the safety domain | ONNX Runtime allocates inside `Run()`, which breaks the rule the safety lane's runtimes keep |

Its log lines go to the service log (slogger2 on QNX). `make test` loads
`tests/fake_ort.c`, a stand-in library with the same C API signatures, the
way the real one is loaded. `tests/ort_real.sh` loads the real one, and the
onnx-check workflow runs it with ONNX Runtime 1.29.1 when asked
(`.github/workflows/onnx-check.yml`): the same class as the built-in
runtime for 64 of 64 test vectors with scores within 7.6e-06, a run
stopped inside ONNX Runtime at its client's deadline, no thread of its
own, and the same under `-X` (`results/onnxruntime-20261214/`).
`demo_onnx` is that comparison, for anyone with ONNX Runtime installed.

## Access control [#access-control]

| Permission | Needed for |
|---|---|
| `load` | opening a session on a signed package |
| `invoke` | running inference |
| `lifecycle` | register, verify, activate, approve, rollback, remove, shadow |
| `admin` | developer-mode loads of unsigned models |

On QNX (`SECPOL=1`, the default) these are permissions of the custom secpol
class `scoreai`, checked with `secpol_check_permission()` against the
`_msg_info` the kernel filled in for the message: the client cannot claim to
be someone else. With a policy loaded, the client's type must be allowed
(`allow <client_t> <score-aip type> : scoreai invoke;`). Without one,
libsecpol applies its documented rule: the service's environment
`SECPOL_scoreai_<perm>_GID`, then `SECPOL_scoreai_GID`, then `SECPOL_GID` names
the group the client needs; if none is set the client must be root. `-s`
refuses to run anything without a policy. `scoreai status` prints what is in
force. The Linux server mimics the same group rules with `SO_PEERCRED`.

Opening a session on a safety-domain model needs more than `load`: the
`scoreai/safety` ability on QNX, or the `SECPOL_scoreai_safety_GID` group on
Linux (see "The safety lane" above).

## Versions and the handshake [#versions-and-the-handshake]

The version lives in `include/scoreai_version.h` (SemVer). The first request
on every connection is HELLO: the client sends `AIP_PROTO_VERSION` and its
library version, and the service answers with its protocol, version and pid.
Different protocols are refused on both sides with `SCOREAI_EVERSION`, and a
v0.2 service, which does not know HELLO, is refused the same way. The client
says hello again after every reconnect, so a restarted service from another
release is caught before any session is replayed into it. Protocol 4
(release 0.5.0) adds a detail to package replies, such as what the timing
admission measured; a 0.4 client is refused at its first request.

## QNX and Linux side by side [#qnx-and-linux-side-by-side]

| | QNX OS 8.0 | Linux (development) |
|---|---|---|
| Transport | resource manager, `devctlv()` | `SOCK_SEQPACKET` UNIX socket |
| Priority of the serving thread | the client's (inherited) | whatever the service thread has |
| QM workers | `SCHED_SPORADIC` budget | plain threads |
| Deadline delivery | kernel unblock pulse | client `CANCEL` frame |
| Client identity | kernel `_msg_info` | `SO_PEERCRED` |
| Access control | libsecpol | the same group rules, emulated |
| Large inputs | `shm_create_handle()` for the service PID, read-only | memfd sealed against writes |
| Trace | `trace_logi()` user events | none |

## Observability [#observability]

- `cat /dev/score/status`: the resource manager attaches a second, read-only
  pathname whose read handler renders a snapshot of the service, every
  model's p50/p99/max and every package's state. Any shell, script or tool
  can read it; no client library needed. A second instance on another path
  uses `<path>.status`.
- `slog2info -b score-aip`: the service's log in slogger2, next to the rest
  of the system's.
- `scoreai status`: totals, QM scheduling, access control in force.
- `scoreai top` and `scoreai models`: per-model invokes, timeouts, partials,
  p50, p99 and max over the last 512 requests, memory, and CPU seconds.
- CPU time: the core reads the per-thread CPU clock
  (`CLOCK_THREAD_CPUTIME_ID`) before and after every runtime call. Each reply
  carries `cpu_ns` next to `latency_ns`, and each model keeps a total. Wall
  time says how long a request took; CPU time says what the model cost,
  whatever it waited for. QNX 8.0 dropped adaptive partitioning and points to
  sporadic scheduling and per-thread runtime clocks instead: the QM workers
  use the first, this uses the second.
- Priority proof: before each runtime call the core reads the thread's
  current priority (`sched_curpriority` on QNX). Replies carry it as
  `served_prio`, models keep the last one next to its client's priority, and
  `cat /dev/score/status` prints both as `PRIO` and `FROM`. On QNX a safety
  request runs in the thread that received it, so the two match: inheritance
  you can read, not just a claim. A Linux socket server shows its own
  priority instead.
- Trace events (`_NTO_TRACE_USERFIRST` + n, inserted with `trace_logi` and
  `trace_logf`): 0 identity string, 1 submit, 2 start, 3 done, 4 cancel,
  5 partial, 6 request received (client pid and tid), 7 deadline unblock.
  Capture with `tracelogger`, read with `traceprinter` or the Momentics
  System Profiler next to the kernel's scheduling events. See "The kernel's
  own record" below.
- `demo_drive -j`: one JSON state object every 100 ms, the trace format the
  dashboard replays.

### The kernel's own record [#the-kernels-own-record]

Every number above comes from the service measuring itself. The QNX kernel
can check it independently: the instrumented `procnto` (QNX 8.0 ships only
instrumented kernels) records every thread state change and message with a
timestamp, and score-aip inserts its own events into the same stream.

During the QNX run, `tracelogger -n 0 -s 2 -F1 -F2` records 2 s of the
mixed benchmark (perception at 50 Hz, two planner clients), and a
`scoreai status` inside the window emits the identity event that names the
service's pid, its event base and the QM CPU mask. `traceprinter` turns the
`.kev` into text; `tools/kernel_trace.py` then reads it back:

| Question | How the trace answers it |
|---|---|
| How long was the perception client blocked? | Its thread's `THREPLY` (or `THSEND`) event before our RECV event, to its `THREADY` event after our DONE event |
| How long did the model run? | Our START and DONE events, on the thread the kernel shows running on that CPU |
| Did anything take the CPU from a safety request? | Every `THRUNNING` on that CPU between START and DONE that is not the server thread |
| Did the LLM stay on its CPU? | The CPUs on which the threads that ran QM jobs ever appear as `THRUNNING`, against the mask in the identity event |
| Who used each CPU? | Time between consecutive `THRUNNING` events, by role |

It writes `kernel_trace.md`, `kernel_trace.svg` (a per-CPU timeline) and a
RESULT line that `tools/compare_results.py` puts in the Linux and QNX table.
The `.kev` file stays in the results for anyone who wants to open it in the
Momentics System Profiler. The tool is tested on a synthetic capture in the
format of the QNX 8.0 System Analysis Toolkit guide
(`tests/test_kernel_trace.py`); the first real capture is the QNX run's.

---

*From [docs/ARCHITECTURE.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/ARCHITECTURE.md) in the repository.*