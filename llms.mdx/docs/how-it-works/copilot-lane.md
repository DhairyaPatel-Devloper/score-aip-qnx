# The co-pilot lane (/docs/how-it-works/copilot-lane)

The co-pilot is a language model. In the demo it has 449,760 parameters, trained in this repository and small on purpose, so the whole demo runs in a QNX virtual machine on a laptop. The service treats it the way it would treat a large one: it answers token by token, can be stopped at a deadline with the tokens so far, and gets a CPU allowance.

## An allowance, not the whole CPU [#an-allowance-not-the-whole-cpu]

QM requests (Quality Managed: the automotive name for software without a safety rating) go into a queue ordered by client priority, then by deadline. Worker threads take them from there. On QNX those workers are scheduled `SCHED_SPORADIC`:

- **priority 10 for 20 ms of each 100 ms**, its budget;
- **then priority 2**, background, until the budget refills;
- **on CPU 1 only** (`-Q cpu=1`, a `ThreadCtl(_NTO_TCTL_RUNMASK)` runmask), so CPU 0 stays free for the safety lane.

The budget is a guarantee and a cap at once. Alone, the planner uses a whole core: after its 20 ms it only drops to priority 2, and nothing else wants the CPU. Beside a priority-5 hog on every CPU it gets about 20% of a core, because the hogs cannot preempt it at priority 10 and it cannot run below them at 2.

```text title="demo_budget on QNX OS 8.0 (budget.txt)"
QM scheduling: SCHED_SPORADIC prio 10 (budget 20 ms / 100 ms), then 2, on CPU 1 (1 worker)
phase 1, nothing else running: the planner used 100% of one core
phase 2, 2 hog threads at priority 5 on 2 CPUs: the planner used 20% of one core (budget 20%)
  [PASS] the hogs did not starve the LLM: 20% of a core, budget 20%
  [PASS] the LLM stayed near its budget under the hogs: 20%, budget 20%
```

On Linux, with no sporadic scheduling, the same hogs leave the LLM <Num of="linux.budget" digits={0} unit="%" /> of a core. On QNX: <Num of="qnx.budget" digits={1} unit="%" />.

<CpuChart caption="Who used each CPU during the mixed benchmark, from the QNX kernel trace: the LLM workers on CPU 1, CPU 0 left to the safety lane." />

QNX 8.0 dropped adaptive partitioning and points to sporadic scheduling and per-thread CPU clocks instead. Twinlane uses both: the workers are sporadic, and the core reads `CLOCK_THREAD_CPUTIME_ID` before and after every runtime call, so every reply carries `cpu_ns` next to `latency_ns` and every model keeps a total.

## A long generation never holds a service thread [#a-long-generation-never-holds-a-service-thread]

<Mermaid caption="A QM request on QNX. The pool thread is back in MsgReceive() at once; the client stays reply-blocked until a worker replies." chart="sequenceDiagram\nparticipant A as Planner app (prio 10)\nparticipant P as score-aip pool thread\nparticipant Q as QM queue\nparticipant W as Sporadic worker (CPU 1)\nA->>P: devctlv(INVOKE planner), TimerTimeout(400 ms)\nP->>Q: aip_core_submit(): AIP_SUBMIT_QUEUED\nP-->>P: return _RESMGR_NOREPLY, back to MsgReceive()\nNote over A: reply-blocked\nW->>Q: take the job (priority order, then deadline)\nW->>W: generate token by token,<br/>polling aip_should_stop()\nW-->>A: qm_complete(): MsgReplyv(header, tokens)\n" />

At the deadline, the kernel's unblock pulse cancels the job like any other. With `SCOREAI_F_PARTIAL_OK` the caller gets the tokens produced so far, so a slow answer is a shorter answer, not a missing one. In the QNX drive the co-pilot made <Num of="drive.plans" /> plans beside the brake loop, and none ran into its deadline.

## Answers as QNX pulses [#answers-as-qnx-pulses]

A QNX application is often one thread blocked in `MsgReceive()` on its own channel, woken by timers, pulses and messages. `scoreai_invoke_async()` fits that shape: the call returns a ticket at once, and the end of the request arrives as a pulse on the app's channel.

<Mermaid caption="One thread, a 50 Hz safety loop and LLM answers side by side. The kernel guarantees only the service can deliver the event." chart="sequenceDiagram\nparticipant T as App thread (prio 30), MsgReceive loop\nparticipant L as libscoreai\nparticipant K as QNX kernel\nparticipant S as score-aip\nL->>K: MsgRegisterEvent(sigevent, service connection)\nK-->>L: a handle only that server may deliver\nT->>L: scoreai_invoke_async(planner, ...)\nL->>S: INVOKE_ASYNC\nS-->>T: reply at once: ticket 17\nloop every 20 ms\n  K->>T: timer pulse: perception request, at 30\nend\nS->>K: MsgDeliverEvent(saved rcvid, ticket 17 in the value)\nK->>T: pulse: ticket 17 is done\nT->>S: scoreai_collect(17): the answer\n" />

- **Secure event.** `MsgRegisterEvent()` swaps the app's `struct sigevent` for a handle that only the server behind that connection may deliver.
- **The ticket in the pulse.** With an updateable event (`SIGEV_MAKE_UPDATEABLE`) the service puts the ticket in its value, so the app knows which request ended without asking.
- **Priorities stay straight.** A pulse carries a priority, and receiving one normally moves the receiving thread to it. `demo_async` creates its channel with `_NTO_CHF_FIXED_PRIORITY`, so a pulse from a worker that spent its budget (priority 2) cannot drag the priority-30 safety loop down.

```text title="demo_async on QNX OS 8.0 (async.txt)"
  [PASS] language-model answers arrived as pulses and were collected (129)
  [PASS] every pulse carried a ticket we had started, and collected
  [PASS] the same thread kept its 50 Hz safety loop (299 ticks)
  [PASS] no perception deadline missed while the LLM answers arrived (0)
  [PASS] every safety request ran at 30, whatever priority the pulses came at (30..30)
```

## Other runtimes in this lane [#other-runtimes-in-this-lane]

ONNX Runtime runs QM models only. It is opened with `dlopen()` at start-up, before the [lockdown](/docs/how-it-works/security#what-the-service-gives-up), runs with one intra-op and one inter-op thread on the worker that took the request, and is stopped at a deadline with `RunOptionsSetTerminate()`. It allocates inside `Run()`, which breaks the rule the safety lane's runtimes keep, so activation and load refuse it in the safety domain. The QNX VM had no ONNX Runtime installed, so its status line says `onnxruntime unavailable`; the [ONNX check](/docs/project/architecture-notes) ran it on Linux with ONNX Runtime 1.29.1.