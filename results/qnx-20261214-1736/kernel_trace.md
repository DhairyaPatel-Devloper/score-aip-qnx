# What the QNX kernel trace shows

Source: `kernel_trace.txt` (traceprinter output of a tracelogger capture). Window 1999.7 ms on 2 CPUs, 14701 kernel events, 643 of them inserted by score-aip 0.6.21.

Every number below comes from kernel timestamps: the clock the kernel stamps on each scheduling and message event, converted at 2494632718 cycles per second.

## Safety requests (perception)

100 requests served inline at the client's priority. Times in microseconds.

| Measured by the kernel | p50 | p99 | max |
|---|---|---|---|
| Client blocked: send to reply | 97.8 | 530.0 | 1126.4 |
| Model running (start to done) | 33.2 | 204.9 | 271.0 |
| Send to model start | 59.1 | 440.8 | 1055.3 |

**No preemption:** while each safety request was being served, no other thread ran in place of its server thread.

## Where the LLM ran

59 planner (QM) jobs ran on worker thread tid 2, on CPU 1.
The service confined them to CPU 1 (`-Q cpu=`, a ThreadCtl runmask): the kernel kept them there.

## CPU time by role over the window

| CPU | safety request threads | QM workers | other score-aip | clients | idle | other |
|---|---|---|---|---|---|---|
| 0 | 0.8% | 0.0% | 0.1% | 0.4% | 95.6% | 3.1% |
| 1 | 0.2% | 99.2% | 0.0% | 0.0% | 0.0% | 0.6% |

## Deadlines

Deadline unblock pulses in the window: 0 (0 stopped a running job).

The timeline is in kernel_trace.svg. Open the `.kev` file in the QNX Momentics IDE (System Profiler) for every event.
