# QNX next to Linux (/docs/results/qnx-vs-linux)

Every benchmark runs on both kernels with the same commands. The table is written by `tools/compare_results.py` from the two results folders, `results/`<Num of="run.name" /> and `results/linux-20261213`.

<CompareTable />

## What the differences mean [#what-the-differences-mean]

<Accordions type="multiple">
<Accordion title="The priority a request ran at">
QNX: <Num of="qnx.served" /> for a client at 30. Linux: <Num of="linux.served" />. This is the difference the whole design rests on. On QNX the brake request ran at its client's priority inside the service, because the kernel passes the sender's priority to the thread that receives the message. On Linux the socket server's thread has its own priority, whatever the client's. `demo_priority` on QNX: 30 for a client at 30, 10 for a client at 10.
</Accordion>

<Accordion title="The LLM's share beside a CPU hog">
QNX: <Num of="qnx.budget" digits={1} unit="%" /> of a core, its budget. Linux: <Num of="linux.budget" digits={0} unit="%" />. On QNX the LLM's workers are `SCHED_SPORADIC`: a priority-5 hog cannot preempt them at priority 10 while they have budget, and they cannot run below the hog at 2 when they do not. The budget holds both ways. Linux has no such class, and the hog takes the LLM's CPU.
</Accordion>

<Accordion title="Death notice">
QNX: <Num of="qnx.death" digits={3} unit=" ms" />. Linux: <Num of="linux.death" digits={3} unit=" ms" />. The QNX kernel tells the brake loop the moment the service's channel is destroyed, with a pulse that names the connection. Linux reports it through `POLLHUP` on the socket.
</Accordion>

<Accordion title="Hang recovery">
QNX: <Num of="qnx.hang" digits={0} unit=" ms" />. Linux: <Num of="linux.hang" digits={0} unit=" ms" />. The same heartbeat and the same 500 ms limit on both, so both land just past the limit. On QNX the supervisor's kill also releases every client the kernel kept blocked.
</Accordion>

<Accordion title="Absolute latency: why QNX is slower here">
The QNX run was QNX OS 8.0 inside QEMU with KVM on a laptop, with two virtual CPUs and virtualised timers. The Linux reference ran natively on a shared 2-vCPU cloud VM. So the absolute times are not comparable: what is comparable is each kernel's guarantees, and each tail against its deadline. On QNX every brake answer met its 10 ms deadline; the worst took <Num of="drive.max" digits={3} unit=" ms" />.
</Accordion>

<Accordion title="Crash recovery">
QNX: perception answered again <Num of="drive.outage" digits={1} unit=" ms" /> after SIGKILL, with <Num of="drive.unavail" /> frames on the fail-safe meanwhile. Linux: <Num of="linux.outage" digits={1} unit=" ms" />. The kernel removes a dead resource manager's pathname and fails its pending messages at once, so nothing waits for a timeout. In the VM the gap is spent starting a new service process, attaching its path, and reloading each app's models from the store with their signatures and hashes checked again. Through all of it the car ran its fail-safe and nothing collided.
</Accordion>
</Accordions>