# Explain it to anyone (/docs/guides/explain)

Use this whenever you show Twinlane live, in a call, on a still or in the
film. The dashboard is dense, and someone who has never heard of QNX, real
time or a co-pilot cannot read it alone. So: **point at one thing, say what
it is, say why it matters.** One thing at a time, in this order.

## 1. The 20-second setup (before any picture) [#1-the-20-second-setup-before-any-picture]

> A car's computer now runs two very different AIs. One decides whether to
> brake, 50 times a second, and must answer in under 10 milliseconds. The
> other is a chatty language model, the co-pilot, that would happily use the
> whole computer. Twinlane is one QNX service that gives each its own lane,
> so the brake never waits behind the chatter.

If they want one moment from the real run:

> In our drive on QNX, a pedestrian steps out 31 metres ahead of a car doing
> 61 km/h: 1.8 seconds. At that instant the co-pilot is busy, using 99% of
> its CPU. The brake answer still came back in well under a millisecond.

## 2. The two lanes, in one picture [#2-the-two-lanes-in-one-picture]

Show [the problem](/brand/docs/docs_gallery_02-the-problem.png) or the story pictures on the
site's [problem page](https://twinlane.dualmindlab.tech/docs/problem).

| Point at | Say | Why it's there |
|---|---|---|
| The left picture, one lane | "On an ordinary system, both AIs share one lane. The brake decision waits behind the co-pilot." | This is the problem. Fair sharing is wrong when one answer is urgent. |
| The right picture, two lanes | "On QNX, Twinlane gives the brake its own lane. It never waits." | This is the idea. |
| The 20% sign | "The co-pilot gets a fixed slice of one CPU, and never more." | It is useful but optional; it must not take the brake's computer. |

## 3. Point by point, on the dashboard [#3-point-by-point-on-the-dashboard]

Open the dashboard (live from `./twinlane qnx`, or the replay at
[twinlane.dualmindlab.tech/demo](https://twinlane.dualmindlab.tech/demo)).
The [numbered still](/brand/docs/docs_gallery_05-dashboard.png) has the same order.

| Point at | Say | Why it's there |
|---|---|---|
| The whole picture | "This is the dashboard. QNX itself serves it, from inside the virtual machine, to this browser." | So nobody thinks it's a mock-up. |
| The road, top left | "The car, and what its sensor sees. Only the beams that hit something are drawn." | The brake model's input, in a picture. |
| The pedestrian | "Something in our lane, this far ahead." | The reason to brake. |
| The big word | "The decision: clear, caution or brake. Brake lights come on with BRAKE." | The brake model's answer, 50 times a second. |
| Safety lane, deadline misses | "Every brake answer against its 10 ms deadline. Late: zero." | A late answer is a wrong answer. |
| Safety lane, "served at priority 30" | "The brake loop asks at priority 30, and the service ran its request at 30. On Linux the same code runs it at 0." | This is what QNX does that Linux can't: the message carries the priority. |
| Co-pilot lane | "The language model's advice, how long it took, and its budget: 20 ms of CPU in every 100." | The co-pilot keeps working, inside its limit. |
| Models and policy | "Which signed models run, the last approved one, and a new version proving itself in shadow." | Updates that cannot hurt the car. |
| Decisions | "Every refusal, upgrade, rollback and fault, as it happens." | The story of the drive. |

## 4. When things break (the 38-second mark) [#4-when-things-break-the-38-second-mark]

> At 38 seconds we kill the whole AI service, on purpose. QNX cleans up the
> dead service at once, a supervisor starts a new one, and the brake answers
> again in a fraction of a second. In between, the car does the safe thing,
> and a black box says what was running when it died.

Point at the decisions list, then at the safety lane's outage line.

## 5. Strict on purpose, and why [#5-strict-on-purpose-and-why]

Some things are meant to be strict, because they protect the brake.

| Strict on purpose | Why |
|---|---|
| The brake lane has **no queue**. | A queue is a place to wait. The request runs at once, in the thread that received it. |
| The co-pilot is **capped at 20%** when the computer is busy. | However it is asked, it cannot take the brake's CPU. When nothing else wants the CPU, it may use all of it. |
| Every model is **checked twice**: at verify and again at activate. | A model is code. A forged or edited one never runs. |
| A new model is **timed on this computer** before it may drive. | A signature says who made it, not whether it is fast enough here. |
| Only apps **the kernel vouches for** can open the brake model. | An infotainment app could otherwise use it up. |
| Once running, the service **locks away 30 powers** it never needs. | If it is ever hijacked, it can do very little. |

## 6. Why QNX, in one sentence each [#6-why-qnx-in-one-sentence-each]

- **A message carries its sender's priority**, so the brake is served at the brake's priority.
- **The kernel enforces the deadline**: when it passes, the service is told, and the model stops with a clean answer.
- **Sporadic scheduling** gives the co-pilot a budget that is a guarantee and a cap at once.
- **The kernel cleans up a dead server at once**, so a crash costs a fraction of a second, not the brake.
- **The kernel's own trace** confirms it: 0 of 100 brake requests were preempted.

## 7. Close (10 seconds) [#7-close-10-seconds]

> Two AIs, one QNX computer, each in its own lane. The brake never waits,
> the co-pilot keeps to its budget, and only signed models drive. It runs
> with one command: `./twinlane qnx`. The car is simulated; the service, the
> models and QNX are real.

## Words to use, words to avoid [#words-to-use-words-to-avoid]

- Say **brake decision** or **brake answer**, not "inference" or "perception request", to anyone who isn't an engineer.
- Say **co-pilot** for the language model, and **lane** for what the code calls a domain (safety, QM).
- Say **on time** and **never late**; say "deterministic" only to engineers, and only with a number.
- Say **QNX OS 8.0 in a virtual machine on a laptop** for where the numbers come from, and **the same code on Linux** for the comparison.
- Say **simulated car**, **small models we trained**, and **research prototype**. Never "certified", "production-ready" or "guaranteed safe".
- Say **measured in our run**, and give the number; point to `results/qnx-20261214-2025/` if asked where it comes from.

---

*From [docs/EXPLAIN.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/EXPLAIN.md) in the repository.*