| | Linux (`linux-20261213`) | QNX OS 8.0 (`qnx-20261214-1801`) |
|---|---|---|
| Perception p50 / p99 / worst, 2 LLM clients (`demo_mixed`, 50 Hz, 10 ms deadline) | 0.049 / 0.105 / 0.218 ms, 0 misses | 0.733 / 1.538 / 3.178 ms, 0 misses |
| The same with no LLM load | 0.092 / 0.130 / 0.175 ms, 0 misses | 0.887 / 2.054 / 3.254 ms, 0 misses |
| Drive scenario: p50 / p99 / worst, misses | 0.072 / 0.180 / 2.368 ms, 0 misses | 0.139 / 0.720 / 1.581 ms, 0 misses |
| Drive scenario: 20 ms tick wake-up lateness p99 / worst | 0.038 / 0.225 ms | 1.144 / 3.116 ms |
| Drive scenario: collisions, plans (full / partial / timeout) | 0, 42 (41 / 0 / 0) | 0, 43 (42 / 0 / 0) |
| Median answer: time in the model / trip through the service (IPC, checks, copies) | 0.014 / 0.058 ms | 0.032 / 0.100 ms |
| Priority a request ran at inside the service | 0 for a priority-30 client | 30 for a priority-30 client; `demo_priority`: 30 for 30, 10 for 10 |
| LLM CPU share, alone / with a priority-5 hog on every CPU (`demo_budget`) | 99% / 8% of a core (no budget) | 100% / 20% of a core (budget 20%) |
| Crash recovery: SIGKILL the service, time until perception answers again | drive: 30 ms, 1 fail-safe frame(s); `demo_restart`: 6 ms | drive: 167 ms, 8 fail-safe frame(s); `demo_restart`: 29 ms |
| Hang recovery: SIGSTOP the service, time until perception answers again (heartbeat, 500 ms limit) | 549 ms; black box: hung, no heartbeat | 551 ms; black box: hung, no heartbeat |
| Death notice: SIGKILL the service between two 20 ms ticks, time until the loop knows (QNX: _PULSE_CODE_COIDDEATH; Linux: POLLHUP) | 1.610 ms; answers again after 40 ms | 0.311 ms; answers again after 46 ms |
| Drive with the operating-domain monitor (0.6.0 on): answers flagged outside perception's trained domain, frames the lane rule held | 1057 flagged, 111 held | 1057 flagged, 111 held |
| Drive with perception 1.1.0 in shadow (0.6.18 on): scans compared before the crash test, agreement, dropped, the shadow's run time p99 | 1,850 compared, 87.6% agree, 0 dropped, p99 27 us | 1,901 compared, 88.0% agree, 0 dropped, p99 100 us |
| Operating-domain monitor (`demo_odd`): the service's verdict matches the offline one; wrong answers flagged; out-of-domain request refused | 6/6 match; 4 of 5 wrong answers flagged; refused 1; perception 1.1.0 installed, the creeping scan inside its domain and answered right, rolled back | 6/6 match; 4 of 5 wrong answers flagged; refused 1; perception 1.1.0 installed, the creeping scan inside its domain and answered right, rolled back |
| Black box after the crash: names the dead service and the request in flight | yes: killed by signal 9, planner in flight | yes: killed by signal 9, planner in flight |
| Safety lane: trusted client / untrusted client on the safety model, untrusted on the QM planner | opens / refused, planner opens (group rule) | opens / refused, planner opens, locked ability not retaken (kernel-checked ability) |
| Kernel trace (QNX tracelogger): perception requests preempted / client blocked p50, p99 / CPUs the LLM workers ran on | not recorded | 0 of 100 preempted, blocked 104.1 / 327.6 us, LLM on CPU 1 |
| Drive trace checks (`check_drive.txt`) | 17 pass, 0 fail | 21 pass, 0 fail |
