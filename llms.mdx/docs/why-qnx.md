# Why QNX (/docs/why-qnx)

The same code runs on Linux, and that is how CI tests it. But on Linux the brake request is served at whatever priority the service thread happens to have, the LLM can take every CPU, and a hung service holds its clients until someone notices. On QNX OS 8.0 the kernel itself does the things that matter. These are the ones Twinlane uses.

<Cards>
<Card title="Message passing with priority inheritance">
A request is a message to a resource manager, and the thread that receives it runs at the sender's priority. The brake loop at 30 is served at 30. **Measured:** served at <Num of="qnx.served" /> for a client at 30; Linux: <Num of="linux.served" />.
</Card>

<Card title="Kernel timeouts and unblock pulses">
`TimerTimeout()` on the send and the reply; when it fires after the service took the request, the kernel sends the service an unblock pulse and the model stops at its next layer or token. **Code:** `qnx_unblock()`.
</Card>

<Card title="SCHED_SPORADIC and runmasks">
The LLM's workers get 20 ms of CPU per 100 ms at priority 10, then priority 2, on CPU 1 only. **Measured:** <Num of="qnx.budget" digits={1} unit="%" /> of a core beside a CPU hog; Linux: <Num of="linux.budget" digits={0} unit="%" />.
</Card>

<Card title="Deferred replies and pulses">
`_RESMGR_NOREPLY` frees the service thread during a long generation; `MsgReplyv()` answers later. `MsgRegisterEvent()` and `MsgDeliverEvent()` bring async answers as secure pulses. **Measured:** 129 answers as pulses beside a 50 Hz loop, 0 misses.
</Card>

<Card title="Kernel clean-up of a dead server">
When a resource manager dies, the kernel removes its pathname and fails pending messages at once. `_PULSE_CODE_COIDDEATH` names the dead connection. **Measured:** back in <Num of="drive.outage" digits={1} unit=" ms" />; told in <Num of="qnx.death" digits={3} unit=" ms" />.
</Card>

<Card title="Custom abilities">
`procmgr_ability_create()` makes `scoreai/safety`; `ConnectClientInfoAble()` asks the kernel whether a sender holds it. **Measured:** the untrusted app refused, a locked ability not retaken.
</Card>

<Card title="Ability lockdown">
One `procmgr_ability()` call denies and locks 30 abilities after start-up, 32 with `-X` (no `prot_exec`). Not even root can hand them back. **Code:** `lockdown()`.
</Card>

<Card title="secpol">
Per-operation permissions in a custom class, checked against the `_msg_info` the kernel filled in. The client cannot claim to be someone else. **Code:** `os/qnx/aip_access_qnx.c`.
</Card>

<Card title="Resource manager pathnames">
`/dev/score/aip` for requests and `/dev/score/status` as a readable file: `cat` shows every model's p50, p99, PRIO and FROM, no client library needed.
</Card>

<Card title="Shared-memory handles">
Large inputs travel as `shm_create_handle()` handles, single-use, read-only and bound to the service's pid, so the service can neither write into a client's buffer nor read past it.
</Card>

<Card title="The instrumented kernel">
QNX 8.0 ships instrumented kernels. `tracelogger` records every thread state change; the service adds its own events. **Measured:** 0 of <Num of="qnx.safety_jobs" /> brake requests preempted.
</Card>

<Card title="Eclipse S-CORE, priority 1">
The S-CORE AI Platform feature request lists QNX as a priority-1 target. Twinlane implements its model execution and lifecycle parts on QNX.
</Card>
</Cards>

## The same code, two kernels [#the-same-code-two-kernels]

<Mermaid caption="What the kernel does for each step of a brake request, on QNX and on Linux." chart="flowchart LR\nsubgraph Q[\"QNX OS 8.0\"]\n  direction TB\n  q1[\"devctlv(): a message\"] --> q2[\"received at the sender's priority\"]\n  q2 --> q3[\"deadline: kernel unblock pulse\"]\n  q3 --> q4[\"service dies: kernel cleans up,<br/>COIDDEATH pulse\"]\nend\nsubgraph L[\"Linux\"]\n  direction TB\n  l1[\"send() on a socket\"] --> l2[\"received at the service<br/>thread's own priority\"]\n  l2 --> l3[\"deadline: the client sends CANCEL\"]\n  l3 --> l4[\"service dies: POLLHUP\"]\nend\n" />

<CompareTable />

<Callout title="Reading the absolute times">
The QNX run was QNX OS 8.0 inside QEMU with KVM on a laptop, two virtual CPUs; the Linux reference ran on a shared 2-vCPU cloud VM. Virtualised timers make QNX's absolute times slower here than they would be on hardware. What carries over is what the kernel guarantees: the priority a request runs at, the budget the LLM keeps, deadlines held under load, and recovery in milliseconds.
</Callout>