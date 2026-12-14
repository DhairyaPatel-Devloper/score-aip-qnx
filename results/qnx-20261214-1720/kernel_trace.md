# What the QNX kernel trace shows

Source: `kernel_trace.txt` (traceprinter output of a tracelogger capture). Window 2000.3 ms on 2 CPUs, 18780 kernel events, 671 of them inserted by score-aip 0.6.21.

Every number below comes from kernel timestamps: the clock the kernel stamps on each scheduling and message event, converted at 2495324785 cycles per second.

## Safety requests (perception)

100 requests served inline at the client's priority. Times in microseconds.

| Measured by the kernel | p50 | p99 | max |
|---|---|---|---|
| Client blocked: send to reply | 81.9 | 327.8 | 364.8 |
| Model running (start to done) | 28.3 | 193.2 | 311.0 |
| Send to model start | 51.5 | 124.4 | 164.8 |

**No preemption:** while each safety request was being served, no other thread ran in place of its server thread.

## Where the LLM ran

66 planner (QM) jobs ran on worker thread tid 2, on CPU 1.
The service confined them to CPU 1 (`-Q cpu=`, a ThreadCtl runmask): the kernel kept them there.

## CPU time by role over the window

| CPU | safety request threads | QM workers | other score-aip | clients | idle | other |
|---|---|---|---|---|---|---|
| 0 | 0.5% | 0.0% | 0.0% | 0.3% | 96.1% | 3.1% |
| 1 | 0.3% | 98.5% | 0.0% | 0.1% | 0.0% | 1.0% |

## Deadlines

Deadline unblock pulses in the window: 0 (0 stopped a running job).

The timeline is in kernel_trace.svg. Open the `.kev` file in the QNX Momentics IDE (System Profiler) for every event.
