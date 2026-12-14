# What the QNX kernel trace shows

Source: `kernel_trace.txt` (traceprinter output of a tracelogger capture). Window 1999.7 ms on 2 CPUs, 17973 kernel events, 619 of them inserted by score-aip 0.6.22.

Every number below comes from kernel timestamps: the clock the kernel stamps on each scheduling and message event, converted at 2524377341 cycles per second.

## Safety requests (perception)

100 requests served inline at the client's priority. Times in microseconds.

| Measured by the kernel | p50 | p99 | max |
|---|---|---|---|
| Client blocked: send to reply | 104.1 | 327.6 | 332.6 |
| Model running (start to done) | 36.1 | 166.5 | 167.7 |
| Send to model start | 62.0 | 240.8 | 280.5 |

**No preemption:** while each safety request was being served, no other thread ran in place of its server thread.

## Where the LLM ran

53 planner (QM) jobs ran on worker thread tid 2, on CPU 1.
The service confined them to CPU 1 (`-Q cpu=`, a ThreadCtl runmask): the kernel kept them there.

## CPU time by role over the window

| CPU | safety request threads | QM workers | other score-aip | clients | idle | other |
|---|---|---|---|---|---|---|
| 0 | 0.7% | 0.0% | 0.0% | 0.4% | 96.1% | 2.9% |
| 1 | 0.1% | 98.6% | 0.0% | 0.0% | 0.0% | 1.2% |

## Deadlines

Deadline unblock pulses in the window: 0 (0 stopped a running job).

The timeline is in kernel_trace.svg. Open the `.kev` file in the QNX Momentics IDE (System Profiler) for every event.
