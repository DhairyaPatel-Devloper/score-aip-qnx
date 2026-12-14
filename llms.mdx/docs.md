# Introduction (/docs)

A car's computer has to run AI with very different stakes side by side. The model that decides whether to brake must answer within milliseconds, every time. The LLM co-pilot that explains the road can wait, but it must not take the CPU from anything that matters. Both must be the models the manufacturer signed, and a bad update must be reversible.

**Twinlane** is one service that runs both on QNX OS 8.0, each in its own lane. Its code, commands and repository are called **score-aip**: it implements the model execution and model lifecycle parts of the [Eclipse S-CORE AI Platform](https://eclipse-score.github.io/score/main/features/ai_platform/) feature request, which lists QNX as a priority-1 target.

<StoryPair a="one-lane" b="two-lanes" />

<Callout title="New to cars, AI or QNX?">
[Explain it to anyone](/docs/guides/explain) tells the whole idea in plain words: the setup, the dashboard point by point, and why QNX, in one sentence each.
</Callout>

## What it promises, and what the QNX run measured [#what-it-promises-and-what-the-qnx-run-measured]

On <Num of="run.date" />, the whole test suite ran on QNX OS 8.0 in a virtual machine: <Num of="run.steps_ok" /> of <Num of="run.steps" /> steps passed, and <Num of="run.checks_ok" /> of <Num of="run.checks" /> checks on the recorded drive.

<Stats items={[["drive.misses","late brake answers in the 42 s drive"],["drive.p99","p99 brake answer, of a 10 ms deadline",{"digits":3,"unit":" ms"}],["qnx.served","priority the brake request ran at inside the service (client: 30)"],["qnx.budget","LLM CPU beside a CPU hog: its budget held",{"digits":1,"unit":"%"}],["drive.outage","back after the service was killed mid-drive",{"digits":1,"unit":" ms"}],["drive.collisions","collisions in the 42 s drive"]]} />

<Cards>
<Card title="The brake is never late" href="/docs/how-it-works/safety-lane">
Safety requests never queue. On QNX the thread that serves one runs at the priority of the app that sent it, and a kernel timeout stops it at its deadline.
</Card>

<Card title="The LLM gets an allowance" href="/docs/how-it-works/copilot-lane">
The co-pilot runs on budgeted `SCHED_SPORADIC` workers on their own CPU, and answers come back as deferred replies or QNX pulses.
</Card>

<Card title="A crash costs milliseconds" href="/docs/how-it-works/recovery">
A supervisor restarts the service, the kernel cleans up after the dead one, and every app reconnects with its verified models.
</Card>

<Card title="Only signed models run" href="/docs/how-it-works/model-lifecycle">
Ed25519 signatures, SHA-256 hashes, a timing admission on this computer, shadow comparisons and rollback to the last approved version.
</Card>
</Cards>

## See it [#see-it]

This is the real dashboard replaying the drive recorded on QNX: a pedestrian, a forged update, a signed upgrade, a rollback, a blinded sensor, and at 38 s the whole service killed. Press space to play.

<DemoEmbed t={20.95} height={600} />

## Where to go next [#where-to-go-next]

<Cards>
<Card title="The problem" href="/docs/problem" description="Why one computer for both kinds of AI is hard, in pictures." />

<Card title="Try it" href="/docs/quickstart" description="One command: QNX OS 8.0 in a VM, Linux, or a QNX board." />

<Card title="Architecture" href="/docs/how-it-works/architecture" description="The process, the lanes, the store, and every diagram." />

<Card title="Why QNX" href="/docs/why-qnx" description="The QNX features Twinlane is built on, and what each one buys." />

<Card title="Results" href="/docs/results" description="Every number of the QNX run, against its limit and against Linux." />

<Card title="Reference" href="/docs/reference/c-api" description="The C API, the protocol, the CLI, the service and the HTTP endpoints." />
</Cards>

<Callout title="Judging?">
[For judges](/docs/guides/judges) has what to read in one minute and what to try in two, then maps each criterion and both bonus prizes to the code and the output that show it.
</Callout>