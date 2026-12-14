# The kernel trace (/docs/results/kernel-trace)

Every other number on this site comes from the service measuring itself. The QNX kernel can check it independently. QNX 8.0 ships only instrumented kernels: `procnto` records every thread state change and message with a timestamp, and score-aip inserts its own events into the same stream.

During the QNX run, `tracelogger -n 0 -s 2 -F1 -F2` recorded 2 s of the mixed benchmark (perception at 50 Hz, two planner clients). A `scoreai status` inside the window emits the event that names the service's pid, its event base and the QM CPU mask. `traceprinter` turns the capture into text, and `tools/kernel_trace.py` reads it back.

<Stats items={[["qnx.safety_jobs","brake requests in the 2 s window"],["qnx.preempted","preempted by another thread"],["r.kernel_trace.blocked_p50_us","client blocked, median",{"digits":1,"unit":" µs"}],["qnx.blocked_p99","client blocked, p99",{"digits":0,"unit":" µs"}],["r.kernel_trace.qm_cpus","CPU the LLM workers ever ran on"]]} />

<KernelTrace />

## How the trace answers each question [#how-the-trace-answers-each-question]

| Question | How the trace answers it |
|---|---|
| How long was the perception client blocked? | Its thread's `THREPLY` (or `THSEND`) event before our RECV event, to its `THREADY` event after our DONE event |
| How long did the model run? | Our START and DONE events, on the thread the kernel shows running on that CPU |
| Did anything take the CPU from a safety request? | Every `THRUNNING` on that CPU between START and DONE that is not the server thread |
| Did the LLM stay on its CPU? | The CPUs on which the threads that ran QM jobs ever appear as `THRUNNING`, against the mask in the identity event |
| Who used each CPU? | Time between consecutive `THRUNNING` events, by role |

<CpuChart caption="CPU time by role in the 2 s window. CPU 1 is the LLM's; CPU 0 stays almost idle, ready for the safety lane." />

## The service's events [#the-services-events]

| Event | Meaning |
|---|---|
| `_NTO_TRACE_USERFIRST` + 0 | identity: pid, event base, QM CPU mask |
| + 1 | submit |
| + 2 | start |
| + 3 | done |
| + 4 | cancel |
| + 5 | partial |
| + 6 | request received (client pid and tid) |
| + 7 | deadline unblock |

The capture itself, `score-aip.kev`, is in the results folder for anyone who wants to open it in the Momentics System Profiler. The reader is tested on a synthetic capture in the format of the QNX 8.0 System Analysis Toolkit guide (`tests/test_kernel_trace.py`).