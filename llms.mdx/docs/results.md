# Results (/docs/results)

`./twinlane test` built everything with `qcc`, booted QNX OS 8.0 in QEMU and ran every demo and benchmark. The run committed on <Num of="run.date" /> is `results/`<Num of="run.name" />.

```text title="target.txt"
QNX noname 8.0.0 2026/10/30-09:10:05EDT x86pc x86_64
qemu accel: kvm
```

<Stats items={[["run.steps_ok","steps of the run passed (rc=0)"],["run.checks_ok","checks on the drive passed"],["drive.misses","late brake answers"],["drive.collisions","collisions"]]} />

## Every result, against its limit [#every-result-against-its-limit]

<Scorecard caption="Each bar is one result of the QNX run, drawn against the limit it had to meet. Every one is inside." />

## Every step of the run [#every-step-of-the-run]

Each step is a program run on the QNX target; its exit status is in `summary.txt`.

<RunSteps />

## The drive, checked [#the-drive-checked]

After the run, `check_drive.txt` checks the recorded drive on the host, frame by frame.

<DriveChecks />

## The files [#the-files]

Everything above comes from these files, written by the run on the QNX target and committed unchanged.

<ResultFiles />

<Cards>
<Card title="The drive" href="/docs/results/drive" description="Every answer of the 42 s drive, and every event on its timeline." />

<Card title="QNX next to Linux" href="/docs/results/qnx-vs-linux" description="The same code on both kernels: what differs, and why." />

<Card title="The kernel trace" href="/docs/results/kernel-trace" description="The QNX kernel's own record: preemptions, blocked time, CPUs." />
</Cards>