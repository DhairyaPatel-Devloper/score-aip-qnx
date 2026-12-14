// Pieces the docs pages use to show the run's numbers, charts and pictures.
// Everything comes from lib/gen/data.ts, which tools/make_site.py writes
// from the results folders, so the docs cannot drift from the run.
import D from '@/lib/gen/data';

type Path = string;

function get(path: Path): unknown {
  return path.split('.').reduce<unknown>((o, k) => (o as Record<string, unknown>)?.[k], D);
}

/** A number from the run: <Num of="drive.p99" digits={3} unit=" ms" />; scale={0.001} turns us into ms. */
export function Num({ of, digits, unit = '', scale = 1 }: { of: Path; digits?: number; unit?: string; scale?: number }) {
  const raw = get(of);
  const v = typeof raw === 'number' ? raw * scale : raw;
  const text =
    typeof v === 'number'
      ? v.toLocaleString('en-US', digits === undefined ? undefined : { minimumFractionDigits: digits, maximumFractionDigits: digits })
      : String(v ?? '');
  return (
    <span className="tl-num" style={{ color: '#f3f5f6', fontWeight: 600, fontVariantNumeric: 'tabular-nums' }}>
      {text}
      {unit}
    </span>
  );
}

function Fig({ html, caption, label }: { html: string; caption?: string; label: string }) {
  return (
    <figure className="tl-figure not-prose">
      <div className="tl-svg" role="img" aria-label={label} dangerouslySetInnerHTML={{ __html: html }} />
      {caption && <figcaption>{caption}</figcaption>}
    </figure>
  );
}

export const Scorecard = ({ caption }: { caption?: string }) => (
  <Fig html={D.charts.scorecard} label="Every result of the QNX run against its limit" caption={caption} />
);
export const LatencyChart = ({ caption }: { caption?: string }) => (
  <Fig html={D.charts.latency} label="Every perception answer of the drive against its deadline" caption={caption} />
);
export const DriveChart = ({ caption }: { caption?: string }) => (
  <Fig html={D.charts.drive} label="The drive over time with every injected event" caption={caption} />
);
export const CpuChart = ({ caption }: { caption?: string }) => (
  <Fig html={D.charts.cpu} label="CPU time by role from the QNX kernel trace" caption={caption} />
);

const STORY = {
  'one-lane': [D.story.oneLane, 'On an ordinary operating system the brake decision waits behind the LLM'],
  'two-lanes': [D.story.twoLanes, 'With Twinlane on QNX the brake decision has its own lane'],
  crash: [D.story.crash, 'When the software crashes, the service restarts and the brake keeps a safe answer'],
  signed: [D.story.signed, 'Only signed models get in; tampered ones are refused'],
  sees: [D.story.sees, 'What the brake model sees: 64 beams, a pedestrian, BRAKE'],
} as const;

/** One of the story pictures (tools/illustrations.py). */
export function Story({ name, caption }: { name: keyof typeof STORY; caption?: string }) {
  const [html, label] = STORY[name];
  return <Fig html={html} label={label} caption={caption} />;
}

/** Two story pictures side by side. */
export function StoryPair({ a, b }: { a: keyof typeof STORY; b: keyof typeof STORY }) {
  return (
    <div className="not-prose" style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fit, minmax(300px, 1fr))', gap: '1rem', margin: '1.5rem 0' }}>
      {[a, b].map((n) => (
        <div key={n} className="tl-figure" style={{ margin: 0 }}>
          <div className="tl-svg" role="img" aria-label={STORY[n][1]} dangerouslySetInnerHTML={{ __html: STORY[n][0] }} />
        </div>
      ))}
    </div>
  );
}

const md = (s: string) =>
  s.split(/(`[^`]+`)/).map((p, i) => (p.startsWith('`') ? <code key={i}>{p.slice(1, -1)}</code> : p));

/** compare.md of the run: QNX next to Linux. */
export function CompareTable() {
  return (
    <table>
      <thead>
        <tr>
          <th>Measured</th>
          <th>Linux, same code</th>
          <th>QNX OS 8.0</th>
        </tr>
      </thead>
      <tbody>
        {D.compare.map(([a, b, c]: string[]) => (
          <tr key={a}>
            <td>{md(a)}</td>
            <td>{md(b)}</td>
            <td style={{ color: '#f3f5f6' }}>{md(c)}</td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

function Ok({ text }: { text: string }) {
  return (
    <div style={{ display: 'flex', gap: 8, alignItems: 'center', padding: '7px 10px', border: '1px solid #1e2730', borderRadius: 8, background: '#0b1015', fontSize: '0.88rem' }}>
      <span style={{ width: 18, height: 18, borderRadius: 9, background: '#31d07c', color: '#05080b', fontSize: 12, fontWeight: 700, display: 'inline-flex', alignItems: 'center', justifyContent: 'center', flex: 'none' }}>✓</span>
      {text}
    </div>
  );
}

/** summary.txt: every step of the QNX run and its exit status. */
export function RunSteps() {
  return (
    <div className="not-prose" style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fill, minmax(150px, 1fr))', gap: 8, margin: '1.25rem 0' }}>
      {D.steps.map((step) => <Ok key={String(step[0])} text={String(step[0])} />)}
    </div>
  );
}

/** check_drive.txt: every check of the drive trace. */
export function DriveChecks() {
  return (
    <div className="not-prose" style={{ display: 'grid', gridTemplateColumns: 'repeat(auto-fill, minmax(320px, 1fr))', gap: 8, margin: '1.25rem 0' }}>
      {D.checks.map((c: string) => <Ok key={c} text={c} />)}
    </div>
  );
}

/** lifecycle.txt: what the service answered to bad packages. */
export function LifecycleLines() {
  return (
    <pre className="not-prose" style={{ padding: '14px 18px', border: '1px solid #1e2730', borderRadius: 12, background: '#0b1015', fontSize: 13, lineHeight: 1.7, overflowX: 'auto' }}>
      {D.lifecycle.lines.map((line) => (
        <div key={line[0]}>
          {line[0].padEnd(46)} <span style={{ color: '#ff5a4e' }}>{line[1]}</span>
        </div>
      ))}
    </pre>
  );
}

/** The run's raw files, served by the site. */
export function ResultFiles() {
  const files = ['summary.txt', 'check_drive.txt', 'compare.md', 'results.txt', 'kernel_trace.md', 'kernel_trace.svg', 'target.txt',
    'lifecycle.txt', 'status_live.txt', 'status_file.txt', 'models.txt', 'admission.txt', 'safety_gate.txt', 'restart.txt', 'death.txt', 'budget.txt', 'priority.txt',
    'odd.txt', 'nocode.txt', 'build.log', 'file.txt'];
  return (
    <div className="not-prose" style={{ display: 'flex', flexWrap: 'wrap', gap: 8, margin: '1rem 0' }}>
      {files.map((f) => (
        <a key={f} href={`/results/${f}`} style={{ padding: '5px 11px', border: '1px solid #1e2730', borderRadius: 8, background: '#0b1015', fontFamily: 'var(--font-jbm)', fontSize: 13, color: '#c7ced5', textDecoration: 'none' }}>
          {f}
        </a>
      ))}
      <a href={`${D.repo}/tree/main/results/${D.run.name}`} style={{ padding: '5px 11px', border: '1px solid #2b3540', borderRadius: 8, fontSize: 13, color: '#f3f5f6' }}>
        all of results/{D.run.name} on GitHub
      </a>
    </div>
  );
}

/** The kernel trace timeline the QNX run drew. */
export function KernelTrace() {
  return (
    <figure className="tl-figure not-prose">
      <img src="/results/kernel_trace.svg" alt="QNX kernel trace timeline of the perception requests" style={{ width: '100%', background: '#fff', borderRadius: 8 }} />
      <figcaption>tools/kernel_trace.py drew this from the tracelogger capture of the QNX run.</figcaption>
    </figure>
  );
}

/** The moments of the drive, each a link that opens the replay there. */
export function Moments() {
  const colour: Record<string, string> = { brake: '#ff5a4e', reject: '#ff9f1c', upgrade: '#31d07c', rollback: '#ff9f1c', fault: '#ff9f1c', crash: '#ff5a4e' };
  return (
    <ol className="not-prose" style={{ listStyle: 'none', padding: 0, margin: '1.25rem 0', display: 'grid', gap: 8 }}>
      {D.moments.map((m: { t: number; kind: string; title: string; text: string }) => (
        <li key={`${m.t}-${m.kind}`}>
          <a href={`/demo?t=${m.t.toFixed(2)}`} style={{ display: 'grid', gridTemplateColumns: '64px 1fr', gap: 14, padding: '12px 14px', border: '1px solid #1e2730', borderRadius: 12, background: '#0b1015', textDecoration: 'none' }}>
            <span style={{ fontFamily: 'var(--font-display)', fontSize: 22, color: '#f3f5f6', fontVariantNumeric: 'tabular-nums' }}>{m.t.toFixed(1)} s</span>
            <span>
              <span style={{ display: 'flex', alignItems: 'center', gap: 8, color: '#f3f5f6', fontWeight: 600 }}>
                <span style={{ width: 8, height: 8, borderRadius: 4, background: colour[m.kind] || '#8a949e' }} />
                {m.title}
              </span>
              <span style={{ display: 'block', color: '#c7ced5', fontSize: '0.9rem', marginTop: 2 }}>{m.text}</span>
            </span>
          </a>
        </li>
      ))}
    </ol>
  );
}

/** Key numbers in a row of tiles: <Stats items={[["drive.misses", "late answers"], ...]} /> */
export function Stats({ items }: { items: [string, string, { digits?: number; unit?: string; scale?: number }?][] }) {
  const cols = items.length === 6 ? 3 : Math.min(items.length, 5);
  return (
    <div className="not-prose tl-stats" style={{ ['--cols' as string]: cols, margin: '1.5rem 0' }}>
      {items.map(([of, label, o]) => (
        <div key={of + label} style={{ padding: '14px 16px', border: '1px solid #1e2730', borderRadius: 12, background: '#0b1015' }}>
          <div style={{ fontFamily: 'var(--font-display)', fontSize: cols >= 5 ? 28 : 34, lineHeight: 1, color: '#f3f5f6' }}>
            <Num of={of} {...(o || {})} />
          </div>
          <div style={{ marginTop: 6, color: '#8a949e', fontSize: '0.85rem', lineHeight: 1.3 }}>{label}</div>
        </div>
      ))}
    </div>
  );
}
