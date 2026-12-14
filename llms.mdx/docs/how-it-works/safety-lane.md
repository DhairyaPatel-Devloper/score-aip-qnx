# The safety lane (/docs/how-it-works/safety-lane)

The perception model asks 50 times a second and needs each answer within 10 ms. Three things keep it on time: it never queues, it runs at the priority of the app that asked, and a kernel timer stops it at its deadline.

## No queue, the client's priority [#no-queue-the-clients-priority]

On QNX every request is a message. The app's `devctlv()` on `/dev/score/aip` becomes a `MsgSendv()` to the resource manager, and the kernel runs the thread that receives it at the sender's priority. Twinlane keeps that property all the way to the model: a safety request is served inline, in the very thread that received it, with no hand-off to a worker and no queue in between.

<Mermaid caption="A safety request on QNX. Nothing between the client and the model can make it wait at a lower priority." chart="sequenceDiagram\nparticipant C as Brake loop thread (prio 30)\nparticipant K as QNX kernel\nparticipant P as score-aip pool thread\nC->>C: TimerTimeout(SEND | REPLY, 10 ms)\nC->>K: devctlv(AIP_CMD_INVOKE)\nK->>P: MsgReceive returns; the thread runs at prio 30\nNote over P: qnx_devctl(): unlock the attribute,<br/>aip_access_check(invoke), resmgr_msgread(input)\nP->>P: aip_core_submit(): the runtime runs here,<br/>polling aip_should_stop()\nP-->>C: MsgReplyv(header, output)\n" />

Two details make this work under load:

- **A pool of threads.** While one thread runs an inference, another must be free to receive the unblock pulse that stops it. The service uses a resource-manager thread pool of 2 to 16 threads. Version 0.1 had a single thread, and its deadlines took 2.2 s instead of 200 ms.
- **No lock held during inference.** The resource-manager layer locks the device's attribute structure around each handler, and all clients share one device. `qnx_devctl()` unlocks it for the duration of the request, so a long inference cannot serialise every client.

### Proof you can read: PRIO and FROM [#proof-you-can-read-prio-and-from]

Before each runtime call the core reads the thread's current priority (`sched_curpriority()` on QNX). Every reply carries it as `served_prio`, each model keeps the last one next to its client's priority, and the status file prints both:

```text title="cat /dev/score/status, 79 s into the QNX run (excerpt)"
MODEL          VERSION   DOMAIN   SESS  REQUESTS  TIMEOUT  PARTIAL    P50 ms    P99 ms    MAX ms    CPU s  PRIO  FROM
planner        1.1.0     qm          0       224        0        0    87.069   158.132   175.777     9.66     2    10
planner        1.0.0     qm          3      1257        2       52    63.449   160.789   192.218    41.14     2    10
perception     1.0.0     safety      1      9201        0        0     0.035     0.157     0.816     0.31    30    30
  domain monitor (flags): checked 9003, outside bounds 1962, novel 641, refused 626; latest: range[31] 98.71 m above the trained 96.12
PRIO: priority the last request ran at inside the service. FROM: its client's priority.
Safety requests run in the receiving thread, so PRIO = FROM (message-driven priority
inheritance). QM requests run on sporadic workers at their own priority.
```

In the QNX run, the drive's perception requests ran at <Num of="qnx.served" /> for a client at <Num of="qnx.client" />, every one of them (a check in `check_drive.txt`), and `demo_priority` showed 30 for a client at 30 and 10 for a client at 10. A Linux socket server reports its own priority instead: <Num of="linux.served" />.

## A late answer is a wrong answer: deadlines in three layers [#a-late-answer-is-a-wrong-answer-deadlines-in-three-layers]

<Mermaid caption="Where the deadline is enforced depends on when it fires." chart="flowchart TB\nstart[\"Client arms TimerTimeout(SEND | REPLY, deadline)\"] --> sent{\"Has the service<br/>received the request?\"}\nsent -- \"no\" --> l1[\"Layer 1, client: the kernel unblocks the client<br/>with ETIMEDOUT. The request never ran.\"]\nsent -- \"yes\" --> l2[\"Layer 2, kernel: the client stays blocked and the<br/>service gets an unblock pulse. qnx_unblock() checks<br/>_NTO_MI_UNBLOCK_REQ and cancels the job.\"]\nl2 --> stop[\"The runtime stops at its next safe point<br/>(per layer, per token) and its own thread replies:<br/>ETIMEOUT, or the tokens so far with SCOREAI_F_PARTIAL_OK\"]\nstart --> l3[\"Layer 3, core: the absolute deadline travels in the request;<br/>aip_should_stop() checks it, covering the moment<br/>between MsgReceive() and the job's creation\"]\nclassDef paint fill:#FFD400,stroke:#FFD400,color:#05080B\nclassDef lane fill:#151d25,stroke:#8a949e,color:#f3f5f6\nclassDef stop fill:#2a1416,stroke:#FF5A4E,color:#ffd9d6\nclassDef go fill:#0f2219,stroke:#31D07C,color:#d6ffe8\nclass start paint\n" />

On Linux, layer 2 is a `CANCEL` frame the client sends when its own timer expires; the service answers the same way.

<Callout title="Two rules for deferred replies" type="warn">
QNX gives a client thread the same receive ID (`rcvid`) for its next request once the previous one is answered. So **only the thread that owns a job replies to its rcvid**: `qnx_unblock()` never falls back to `iofunc_unblock_default()`, whose `EINTR` would let the client send its next request while a worker still holds the old rcvid. And **a job leaves the active list before its reply is sent**, so an unblock pulse for a reused rcvid can never cancel a job that is already answered.
</Callout>

## Only trusted apps get the safety lane [#only-trusted-apps-get-the-safety-lane]

A safety model runs inline at the caller's priority and has a fixed number of sessions. If an infotainment app could open it, it could use up those sessions or hold the runtime while the brake loop waits. So a safety-domain load needs more than the `load` permission: the service creates its own QNX ability, `scoreai/safety`, and asks the kernel on every safety load whether the sender holds it (`ConnectClientInfoAble()`). The app sends nothing the service would have to believe. Details on the [security](/docs/how-it-works/security) page.

## What the QNX run measured [#what-the-qnx-run-measured]

<Stats items={[["drive.n","brake answers in the 42 s drive"],["drive.misses","late, against a 10 ms deadline"],["drive.p50","median answer",{"digits":3,"unit":" ms"}],["drive.p99","p99 answer",{"digits":3,"unit":" ms"}],["drive.max","worst answer",{"digits":3,"unit":" ms"}],["qnx.preempted","of 100 requests preempted (kernel trace)"]]} />

The drive ran with two assistant clients loading the LLM the whole time. The tightest benchmark, `demo_mixed`, asks at 50 Hz with a 10 ms deadline while two LLM clients generate: <Num of="r.mixed.n" /> answers, p99 <Num of="r.mixed.p99_us" scale={0.001} digits={3} unit=" ms" />, worst <Num of="r.mixed.max_us" scale={0.001} digits={3} unit=" ms" />, <Num of="r.mixed.misses" /> misses.

<LatencyChart caption="Every perception answer of the QNX drive, against the 10 ms deadline. The run was inside QEMU with KVM on a laptop, where timer wake-ups are virtualised: the worst answer is a host scheduling outlier, still half the deadline." />

The kernel itself agrees. During the mixed benchmark the instrumented QNX kernel recorded <Num of="qnx.safety_jobs" /> perception requests: none was preempted by another thread, and the client was blocked for <Num of="r.kernel_trace.blocked_p50_us" digits={1} unit=" µs" /> at the median and <Num of="qnx.blocked_p99" digits={0} unit=" µs" /> at p99. See [the kernel trace](/docs/results/kernel-trace).