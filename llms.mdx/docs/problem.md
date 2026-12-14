# The problem (/docs/problem)

## Two kinds of AI, one computer [#two-kinds-of-ai-one-computer]

Cars are moving many functions onto fewer, bigger computers. Two kinds of AI then end up side by side:

- **The safety AI.** A perception model looks at the road 50 times a second and says CLEAR, CAUTION or BRAKE. Each answer is due within 10 ms. An answer that comes late is as bad as a wrong one.
- **The co-pilot.** A language model explains the road, plans the trip, answers the driver. One answer takes hundreds of milliseconds of CPU, and nobody is hurt if it takes a little longer.

Both run on the same CPUs. Both are software that someone will update over the air.

<Story name="one-lane" caption="An ordinary operating system shares the CPU fairly. Fair is wrong here: the brake decision waits behind the LLM." />

## What goes wrong [#what-goes-wrong]

On a general-purpose system, nothing in the way the two programs talk to the service that runs the models says which request matters more. The service thread that picks up the brake request has its own priority, not the brake loop's. When the LLM is busy, the brake answer waits in line.

That is only the first of six ways it can go wrong:

| What happens | Without care | What Twinlane does | Where |
|---|---|---|---|
| The LLM is busy when the brake asks | The brake answer waits | Safety requests never queue and run at their client's priority | [Safety lane](/docs/how-it-works/safety-lane) |
| The LLM wants every CPU | Everything else slows down | The LLM gets a CPU budget and its own CPU | [Co-pilot lane](/docs/how-it-works/copilot-lane) |
| The AI service crashes or hangs | The brake loop is stuck | Supervisor, heartbeat, kernel clean-up, reconnect | [Recovery](/docs/how-it-works/recovery) |
| A forged or tampered update arrives | It runs | Signature and hashes are checked; it is refused | [Model lifecycle](/docs/how-it-works/model-lifecycle) |
| A signed model is too slow for this computer | It misses deadlines from its first frame | Timed here before activation, refused if over budget | [Timing admission](/docs/how-it-works/model-lifecycle#timing-admission) |
| The input is unlike the training data | The model answers anyway, just as confidently | A signed monitor flags it; the car holds | [Operating domain](/docs/how-it-works/model-lifecycle#the-operating-domain-is-this-input-like-the-training-data) |

## The idea: two lanes [#the-idea-two-lanes]

Give each kind of AI its own lane in the same service. The safety lane has no queue: the request runs right away, in the thread that received it, at the priority of the app that sent it. The co-pilot lane has a queue, a CPU allowance and a CPU of its own.

<Story name="two-lanes" caption="With Twinlane on QNX, the brake decision has its own lane. The LLM keeps working beside it." />

QNX is what makes the first lane possible. On QNX, requests travel as messages, and the kernel runs the thread that receives a message at the sender's priority. A brake loop at priority 30 is served at 30, even while the LLM works. Twinlane reads that priority back while it serves and reports it, so anyone can check: in the QNX run the brake request ran at <Num of="qnx.served" /> for a client at <Num of="qnx.client" />. The same code on Linux served it at <Num of="linux.served" />.

## When things break [#when-things-break]

The safety function has to survive the AI service itself failing.

<StoryPair a="crash" b="signed" />

- **A crash.** Killed with SIGKILL 38 s into the drive, the service was back <Num of="drive.outage" digits={1} unit=" ms" /> later. In the gap the car counted the <Num of="drive.unavail" /> unanswered frames as CAUTION, its fail-safe.
- **A forged update.** A package signed by the wrong key, or edited after signing, is refused before it can run. The car keeps the model it has.

Read on: [how the two lanes are built](/docs/how-it-works/architecture), or [run it yourself](/docs/quickstart).