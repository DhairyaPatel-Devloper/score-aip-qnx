'use client';
// The landing page: the problem first, in pictures; then what Twinlane does,
// the proof from the QNX run, why QNX, and how to try it.
import { useState } from 'react';
import {
  AiBrain01Icon, Alert02Icon, Analytics01Icon, Car01Icon, ChipIcon, CpuIcon, File01Icon, HourglassIcon, Message01Icon,
  Pulse01Icon, SecurityCheckIcon, SquareLock01Icon, Timer01Icon, Undo02Icon,
} from '@hugeicons/core-free-icons';
import BlurText from '@/components/reactbits/BlurText.jsx';
import CountUp from '@/components/reactbits/CountUp.jsx';
import SpotlightCard from '@/components/reactbits/SpotlightCard.jsx';
import Stepper, { Step } from '@/components/reactbits/Stepper.jsx';
import D from '@/lib/gen/data';
import { Footer, Icon, Svg, fmt } from '@/components/ui';

function Copy({ text }) {
  const [done, setDone] = useState(false);
  return (
    <button type="button" onClick={() => navigator.clipboard?.writeText(text).then(() => { setDone(true); setTimeout(() => setDone(false), 1400); })}>
      {done ? 'Copied' : 'Copy'}
    </button>
  );
}

function Hero() {
  return (
    <div className="hero">
      <div className="wrap cols">
        <div>
          <h1>
            <BlurText text="The brake never waits" delay={60} animateBy="words" direction="bottom" className="blur-headline" />
          </h1>
          <p className="lede">
            A car's computer now runs two very different AIs: one decides whether to brake, 50 times a second; the other is a
            chatty language model, the co-pilot. Twinlane runs both on one QNX OS 8.0 computer, each in its own lane, so the
            brake is answered first, even when the co-pilot hogs the CPU or crashes.
          </p>
          {D.brake && D.brake.kmh && (
            <p className="hero-moment">
              In our drive on QNX: <b>{Math.round(D.brake.kmh)} km/h</b>, a pedestrian <b>{Math.round(D.brake.m)} m</b> ahead,
              the co-pilot at <b>{Math.round(D.brake.cpu)}%</b> of its CPU. <span className="brake">BRAKE</span>, on time.
            </p>
          )}
          <div className="cta">
            <a className="btn primary" href="/demo">Watch the drive on QNX</a>
            <a className="btn" href="/docs">Read the docs</a>
          </div>
          <div className="cmd">
            <code>./twinlane qnx</code><span>one command: QNX boots, the drive starts</span><Copy text="./twinlane qnx" />
          </div>
        </div>
        <div className="art panel"><Svg html={D.story.twoLanes} label="The brake decision in its own lane, the LLM in the other, held to 20%" /></div>
      </div>
    </div>
  );
}

function Band() {
  const d = D.drive;
  return (
    <div className="band">
      <div className="wrap">
        <div><b><CountUp from={50} to={d.misses} duration={1.6} /></b><span className="lab">late brake answers out of {fmt(d.n)}, on QNX OS 8.0</span></div>
        <div><b><CountUp to={d.outage} decimals={1} duration={1.6} /> ms</b><span className="lab">to answer again after the software was killed</span></div>
        <div><b><CountUp to={Math.round(D.qnx.budget)} duration={1.6} />%</b><span className="lab">CPU the LLM keeps to, even beside a CPU hog</span></div>
        <div><b><CountUp to={D.qnx.preempted} duration={1.6} /> of {D.qnx.safety_jobs}</b><span className="lab">brake requests interrupted, by the QNX kernel's own trace</span></div>
      </div>
    </div>
  );
}

function Problem() {
  return (
    <section id="problem" className="story">
      <div className="wrap">
        <div className="eyebrow">The problem</div>
        <h2>One road, two very different drivers</h2>
        <p className="lede">
          A brake model must answer within 10 ms, 50 times a second. A language model wants all the CPU it can get. On an
          ordinary operating system they share one lane, and the brake waits.
        </p>
        <div className="grid2" style={{ marginTop: 40 }}>
          <div className="panel pic"><Svg html={D.story.oneLane} label="On an ordinary operating system the brake decision waits behind the LLM" /></div>
          <div className="panel pic" style={{ borderColor: 'var(--hair2)' }}><Svg html={D.story.twoLanes} label="With Twinlane on QNX the brake has its own lane" /></div>
        </div>
        <div className="points">
          <div className="point"><Icon icon={Car01Icon} /><p>Cars are folding many computers into one central computer, so the brake model and the language model now share a CPU.</p></div>
          <div className="point"><Icon icon={AiBrain01Icon} /><p>The language model is greedy and big: it takes all the CPU it can get, it is updated often, and it can crash.</p></div>
          <div className="point"><Icon icon={Timer01Icon} color="var(--paint)" /><p>The brake model has a hard deadline. One late answer at 100 km/h is almost 30 cm of road nobody saw.</p></div>
        </div>
        <div className="chips">
          <span className="chip">150+ control units in some cars: McKinsey, zonal compute</span>
          <span className="chip">QNX runs in 275+ million vehicles: QNX, Dec 2025</span>
        </div>
      </div>
    </section>
  );
}

function WhenBroken() {
  const d = D.drive;
  return (
    <section className="story">
      <div className="wrap">
        <div className="eyebrow">When things go wrong</div>
        <h2>The co-pilot can crash. The brake keeps going.</h2>
        <div className="grid2" style={{ marginTop: 40 }}>
          <div className="panel pic"><Svg html={D.story.crash} label="When the software crashes the service restarts and the brake keeps a safe answer" /></div>
          <div className="panel pic"><Svg html={D.story.signed} label="Only signed models get in; tampered ones are refused" /></div>
        </div>
        <div className="facts">
          <div className="panel fact"><Icon icon={Alert02Icon} color="var(--paint)" /><b>{d.outage.toFixed(1)} ms</b><span className="lab">from SIGKILL to the next brake answer, {d.collisions} collisions</span></div>
          <div className="panel fact"><Icon icon={HourglassIcon} /><b>{fmt(D.qnx.hang)} ms</b><span className="lab">to bring back a frozen service (heartbeat)</span></div>
          <div className="panel fact"><Icon icon={SecurityCheckIcon} /><b>{D.lifecycle.rejects} of {D.lifecycle.rejects}</b><span className="lab">forged or edited models refused while driving</span></div>
          <div className="panel fact"><Icon icon={Undo02Icon} /><b>rollback</b><span className="lab">a failed update goes back to the last approved model</span></div>
        </div>
      </div>
    </section>
  );
}

function SeeItRun() {
  return (
    <section id="run">
      <div className="wrap">
        <div className="headrow">
          <div>
            <div className="eyebrow">See it run</div>
            <h2>The real QNX run, replayed in your browser</h2>
            <p className="lede">This is the dashboard the QNX target serves, playing back the drive recorded on QNX OS 8.0.
              The car, the pedestrian, every brake answer against its deadline, the LLM's advice, and every decision.</p>
          </div>
          <a className="btn primary" href="/demo">Open the drive demo</a>
        </div>
        <div className="screen"><iframe title="The dashboard replaying the QNX run" src="/replay/qnx/?t=1" loading="lazy" /></div>
      </div>
    </section>
  );
}

function Proof() {
  const d = D.drive;
  return (
    <section id="proof">
      <div className="wrap">
        <div className="eyebrow">Measured on QNX OS 8.0</div>
        <h2>Every result on one chart</h2>
        <p className="lede">What the QNX run measured, each against its limit or goal. Yellow is QNX; the grey tick is the same
          code on Linux. <a href="/docs/results">All the results and their files</a>.</p>
        <div className="panel chart" style={{ marginTop: 36 }}><Svg html={D.charts.scorecard} label="Every result of the QNX run against its limit" /></div>
        <h2 style={{ marginTop: 96 }}>{fmt(d.n)} brake answers. None late.</h2>
        <p className="lede">Each dot is one answer of the 42-second drive, with the planner and two assistant clients keeping
          the LLM busy on the same computer. Median {d.p50.toFixed(3)} ms, p99 {d.p99.toFixed(3)} ms against a 10 ms deadline.</p>
        <div className="panel chart" style={{ marginTop: 36 }}><Svg html={D.charts.latency} label="Every perception answer against the 10 ms deadline" /></div>
        <div className="grid2" style={{ marginTop: 20, gridTemplateColumns: '1.6fr 1fr' }}>
          <div className="panel chart">
            <h3>The drive, and what was done to it</h3>
            <p>Speed, the brake decision, forged packages, an upgrade and a rollback, a blinded sensor, the service killed.</p>
            <Svg html={D.charts.drive} label="The drive over time with the injected faults" />
          </div>
          <div className="panel chart">
            <h3>Where the CPU went</h3>
            <p>From the QNX kernel's own trace: the LLM's workers stayed on CPU 1; {D.qnx.preempted} of {D.qnx.safety_jobs} brake requests were interrupted.</p>
            <Svg html={D.charts.cpuSmall} label="CPU time by role from the kernel trace" />
            <div className="cpu-facts">
              <div><b>{D.qnx.preempted} of {D.qnx.safety_jobs}</b><span>brake requests preempted by another thread</span></div>
              <div><b>{fmt(D.qnx.blocked_p99)} µs</b><span>longest wait of a brake client, p99, by kernel timestamps</span></div>
              <div><b>CPU 1</b><span>the only CPU the LLM's workers ever ran on</span></div>
            </div>
          </div>
        </div>
      </div>
    </section>
  );
}

const WHY = () => {
  const q = D.qnx, l = D.linux, d = D.drive;
  return [
    [Message01Icon, 'Priority inheritance through messages', 'MsgReceive, MsgReplyv', 'A brake request runs inside the service at its own priority, not the server\'s.', `ran at ${q.served}`, `Linux: ${l.served}`],
    [CpuIcon, 'Sporadic scheduling', 'SCHED_SPORADIC', 'The LLM gets 20 ms of CPU every 100 ms, then steps aside: it cannot starve the car.', `${fmt(q.budget)}% beside a hog`, `Linux: ${fmt(l.budget)}%`],
    [Timer01Icon, 'Kernel timeouts', 'TimerTimeout, _NTO_CHF_UNBLOCK', 'The client\'s deadline reaches the service; a late job is stopped and still answers.', `${d.misses} late of ${fmt(d.n)}`, `Linux: ${fmt(l.misses)} late`],
    [Pulse01Icon, 'Death pulses', '_PULSE_CODE_COIDDEATH', 'The brake loop learns at once that the service died, and uses its safe answer.', `${q.death.toFixed(3)} ms`, `Linux: ${l.death.toFixed(3)} ms`],
    [ChipIcon, 'Runmasks', '_NTO_TCTL_RUNMASK', 'The LLM\'s workers stay on CPU 1, away from the brake\'s work.', `${q.qm_cpu0.toFixed(1)}% on CPU 0`, 'Linux: pinned too'],
    [SecurityCheckIcon, 'Abilities and secpol', 'procmgr_ability_create', 'Only trusted clients may use the brake model, checked on the kernel\'s record of the sender.', 'untrusted refused', 'Linux: a group rule'],
    [SquareLock01Icon, 'Lockdown', 'procmgr_ability', 'After start-up the service gives up spawn, fork and hardware access for good.', '30 abilities locked', 'Linux: seccomp with -X'],
    [File01Icon, 'Resource manager', 'resmgr_attach', 'The live state is a file anyone on the target can read: cat /dev/score/status.', 'a status file', 'Linux: a socket command'],
    [Analytics01Icon, 'Kernel tracing', 'trace_logf, tracelogger', 'An independent record of who ran when, from kernel timestamps.', `${q.preempted} of ${q.safety_jobs} preempted`, 'Linux: not recorded'],
  ];
};

function Why() {
  return (
    <section id="why" className="why">
      <div className="wrap">
        <div className="eyebrow">Why QNX</div>
        <h2>The guarantees come from the kernel</h2>
        <p className="lede">Nine QNX OS 8.0 mechanisms Twinlane is built on, what each does for the car, and what it measured
          on QNX, with the same code on Linux beside it.</p>
        <div className="grid3" style={{ marginTop: 40 }}>
          {WHY().map(([ic, t, api, use, v, lin], i) => (
            <SpotlightCard key={t} spotlightColor="rgba(255, 212, 0, 0.16)" intensity={0.12} flare={false} borderGlow={0.35}>
              <div className="card">
                <div style={{ display: 'flex', alignItems: 'center', gap: 12 }}><Icon icon={ic} color={i === 0 ? 'var(--paint)' : 'var(--ink2)'} /><h3>{t}</h3></div>
                <div className="api">{api}</div>
                <p>{use}</p>
                <div className="val"><b>{v}</b><span className="lab">{lin}</span></div>
              </div>
            </SpotlightCard>
          ))}
        </div>
      </div>
    </section>
  );
}

function Bars({ title, rows, note, max }) {
  return (
    <div className="panel chart bars">
      <h3>{title}</h3>
      <div style={{ marginTop: 14 }}>
        {rows.map(([k, v, txt, q]) => (
          <div className="row" key={k}><span>{k}</span><div className="track"><div className={'fill' + (q ? ' q' : '')} style={{ width: `${Math.max(1, 100 * v / max)}%` }} /></div><span className="v">{txt}</span></div>
        ))}
      </div>
      <p style={{ marginTop: 10, marginBottom: 0 }}>{note}</p>
    </div>
  );
}

function VsLinux() {
  const q = D.qnx, l = D.linux, d = D.drive;
  return (
    <section>
      <div className="wrap">
        <div className="eyebrow">Same code, two operating systems</div>
        <h2>What QNX adds that Linux could not</h2>
        <div className="grid2" style={{ marginTop: 36 }}>
          <Bars title="Priority a brake request ran at (client at 30)" max={30} note="On QNX the receiving thread takes the client's priority."
                rows={[['QNX', q.served, String(q.served), 1], ['Linux', l.served, String(l.served)]]} />
          <Bars title="CPU the LLM kept beside a hog (budget 20%)" max={25} note="QNX gives exactly the budget; Linux has none to give."
                rows={[['QNX', q.budget, `${fmt(q.budget)}%`, 1], ['Linux', l.budget, `${fmt(l.budget)}%`]]} />
          <Bars title="Time until a client knows the service died" max={Math.max(q.death, l.death)} note="A kernel death pulse, against POLLHUP on a socket."
                rows={[['QNX', q.death, `${q.death.toFixed(3)} ms`, 1], ['Linux', l.death, `${l.death.toFixed(3)} ms`]]} />
          <Bars title="A frozen service: time until the brake answers again" max={Math.max(q.hang, l.hang)} note="The same heartbeat and 500 ms limit on both."
                rows={[['QNX', q.hang, `${fmt(q.hang)} ms`, 1], ['Linux', l.hang, `${fmt(l.hang)} ms`]]} />
        </div>
        <div className="tip" style={{ marginTop: 20 }}>
          <b>What Linux did better here, and why.</b> Linux ran natively on a cloud machine and QNX inside QEMU on a laptop, with virtual timers, so raw speed favours
          Linux: drive p99 {l.p99.toFixed(3)} ms against {d.p99.toFixed(3)} ms, crash recovery {l.outage.toFixed(1)} ms against {d.outage.toFixed(1)} ms.
          Both stay far inside the deadline. What QNX adds is the guarantees, not speed.
        </div>
      </div>
    </section>
  );
}

function Lifecycle() {
  const L = D.lifecycle;
  const steps = [
    ['Signed', 'Ed25519', 'Each package is signed over a SHA-256 manifest of the model and its monitor, on the build machine.'],
    ['Verified', `${L.rejects} of ${L.rejects} refused`, `Forged packages refused in the drive: ${L.codes.join(', ')}.`],
    ['Admitted', L.adm11.replace(' us', ' µs'), `perception 1.1.0's p99 measured on this computer, inside its 2 ms budget. perception-xl took ${L.admxl}: refused.`],
    ['Shadowed', `${L.shadow_agree}% agree`, `The new version saw ${L.shadow_n} live scans beside the active one and never answered. ${L.shadow_dropped} dropped.`],
    ['Monitored', `${fmt(L.odd_flagged)} flagged`, `Answers outside the model's trained domain were flagged; the lane rule held the car on ${L.odd_held} frames.`],
    ['Rolled back', `${L.rollback_t?.toFixed(1)} s`, `A health check of planner 1.1.0 failed at ${L.health_t?.toFixed(1)} s (injected); the approved last-known-good was back.`],
  ];
  return (
    <section>
      <div className="wrap grid2" style={{ alignItems: 'center', gap: 56 }}>
        <div>
          <div className="eyebrow">Model updates</div>
          <h2>Every new model is checked, timed and watched</h2>
          <p className="lede">A model update is a regulated software update (UN R156). Twinlane takes each new version through six
            steps on the car's own computer before it may answer, and always keeps a way back.</p>
          <pre className="panel" style={{ marginTop: 24, padding: '14px 18px', fontSize: 13, lineHeight: 1.7, overflow: 'auto' }}>
            {L.lines.map(([a, b]) => <div key={a}>{a.padEnd(44)} <span style={{ color: 'var(--stop)' }}>{b}</span></div>)}
          </pre>
          <p style={{ marginTop: 8, color: 'var(--mute)', fontSize: 14 }}>What the service answered in the QNX run (lifecycle.txt).</p>
        </div>
        <Stepper initialStep={1} backButtonText="Back" nextButtonText="Next step" width={520} accentColor="#FFD400" theme="twinlane">
          {steps.map(([t, v, txt]) => (
            <Step key={t}>
              <div style={{ padding: '6px 4px 4px' }}>
                <div style={{ color: 'var(--mute)', fontSize: 14 }}>{t}</div>
                <div style={{ color: 'var(--ink)', font: '600 40px/1 var(--display)', margin: '8px 0 10px' }}>{v}</div>
                <p style={{ fontSize: 15.5 }}>{txt}</p>
              </div>
            </Step>
          ))}
        </Stepper>
      </div>
    </section>
  );
}

function TryIt() {
  const lines = [
    ['git clone ' + D.repo, 'get the code'],
    ['cd score-aip-qnx', ''],
    ['./twinlane qnx', 'QNX OS 8.0 in QEMU: checks this computer, builds with qcc, boots QNX, opens the dashboard'],
    ['./twinlane linux', 'no QNX here? the same drive on Linux, dashboard at localhost:8080'],
    ['./twinlane install root@board', 'a QNX OS 8.0 board over ssh (ARCH=aarch64le for a Raspberry Pi)'],
  ];
  return (
    <section id="try">
      <div className="wrap grid2" style={{ alignItems: 'start', gap: 56 }}>
        <div>
          <div className="eyebrow">Try it</div>
          <h2>One command</h2>
          <p className="lede">With the free QNX SDP 8.0 installed, <code style={{ color: 'var(--paint)' }}>./twinlane qnx</code> does
            everything: the preflight, the QNX image, the build with qcc, the boot, the service and the drive, and opens the
            live dashboard served by QNX.</p>
          <div className="chips">
            <a className="chip" href="/docs/guides/runbook-qnx">Run it on QNX</a>
            <a className="chip" href="/docs/guides/codelab">The codelab, 17 steps</a>
            <a className="chip" href="/docs/guides/judges">For judges</a>
            <a className="chip" href="/docs/results">Every result</a>
          </div>
        </div>
        <div className="panel term">
          <div className="dots"><i /><i /><i /></div>
          {lines.map(([c, t]) => (
            <div className="line" key={c}>
              <div><code className={c === './twinlane qnx' ? 'hot' : ''}><span style={{ color: 'var(--mute)' }}>$ </span>{c}</code>{t && <small>{t}</small>}</div>
              <Copy text={c} />
            </div>
          ))}
        </div>
      </div>
    </section>
  );
}

export function Landing() {
  return (
    <div className="tl">
      <main>
        <Hero />
        <Band />
        <Problem />
        <WhenBroken />
        <SeeItRun />
        <Proof />
        <Why />
        <VsLinux />
        <Lifecycle />
        <TryIt />
      </main>
      <Footer />
    </div>
  );
}
