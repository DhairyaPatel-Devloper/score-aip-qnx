# The drive (/docs/results/drive)

The drive ran on QNX OS 8.0 with the brake loop at priority 30, two assistant clients loading the LLM, perception 1.1.0 in shadow, the operating-domain monitor on, and a fault every few seconds.

<Stats items={[["drive.n","brake answers"],["drive.misses","late (10 ms deadline)"],["drive.p50","median",{"digits":3,"unit":" ms"}],["drive.p99","p99",{"digits":3,"unit":" ms"}],["drive.max","worst",{"digits":3,"unit":" ms"}],["drive.plans","LLM plans beside it"]]} />

## Every answer against the deadline [#every-answer-against-the-deadline]

<LatencyChart caption="Each dot is one perception answer, in the order they came. The line is the 10 ms deadline." />

Where the time goes, at the median: <Num of="r.drive.model_p50_us" digits={1} unit=" µs" /> in the model and <Num of="r.drive.ipc_p50_us" digits={0} unit=" µs" /> for the trip through the service (the message, the checks, the copies).

## The drive over time [#the-drive-over-time]

<DriveChart caption="Speed, the distance to the obstacle, the decision, and every injected event. The gap at 38 s is the crash test." />

## Every moment [#every-moment]

<Moments />

## Replay it [#replay-it]

<DemoEmbed t={37.4} height={600} />