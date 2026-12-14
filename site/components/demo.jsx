'use client';
// The drive demo: the real dashboard replaying the QNX run (or the Linux
// one, same code), with the moments worth seeing one click away.
import { useCallback, useEffect, useRef, useState } from 'react';
import AnimatedList from '@/components/reactbits/AnimatedList.jsx';
import D from '@/lib/gen/data';
import { fmt } from '@/components/ui';

const KIND = { brake: 'var(--stop)', reject: 'var(--stop)', upgrade: 'var(--go)', rollback: 'var(--amber)', fault: 'var(--amber)', crash: 'var(--stop)' };
const RUNS = { qnx: ['QNX OS 8.0', '/replay/qnx/'], linux: ['Linux, same code', '/replay/linux/'] };

export function Demo() {
  const frame = useRef(null);
  const [run, setRun] = useState('qnx');
  const [st, setSt] = useState({ t: 0, playing: true, end: 42 });
  const pending = useRef(null);
  const send = useCallback((msg) => frame.current?.contentWindow?.postMessage({ type: 'twinlane', ...msg }, '*'), []);

  useEffect(() => {
    const on = (ev) => {
      const m = ev.data;
      if (!m || ev.source !== frame.current?.contentWindow) return;
      if (m.type === 'twinlane-state') setSt({ t: m.t, playing: m.playing, end: m.end });
      if (m.type === 'twinlane-ready' && pending.current !== null) { send({ cmd: 'seek', t: pending.current }); pending.current = null; }
    };
    addEventListener('message', on);
    return () => removeEventListener('message', on);
  }, [send]);

  const switchRun = (r) => { if (r === run) return; pending.current = st.t; setRun(r); };
  const items = D.moments.map((m) => ({
    title: m.title, description: m.text, meta: `${m.t.toFixed(1)} s`, t: m.t, kind: m.kind,
  }));
  const next = D.moments.find((m) => m.t > st.t + 0.5);

  return (
    <div className="tl">
      <div className="drive">
        <div className="stage">
          <iframe ref={frame} key={run} title={`The dashboard replaying the ${RUNS[run][0]} run`} src={RUNS[run][1]} />
        </div>
        <aside aria-label="Drive controls">
          <div>
            <div className="seg" role="tablist" aria-label="Which run">
              {Object.entries(RUNS).map(([k, [label]]) => (
                <button key={k} role="tab" aria-selected={run === k} className={run === k ? 'on' : ''} onClick={() => switchRun(k)}>{label}</button>
              ))}
            </div>
            <p style={{ marginTop: 10, color: 'var(--mute)', fontSize: 14 }}>
              {run === 'qnx'
                ? `Recorded on QNX OS 8.0 (x86_64, QEMU with KVM), ${D.run.date}. ${fmt(D.drive.n)} brake answers, ${D.drive.misses} late.`
                : 'The same code on Linux: it works, but the service does not take the brake\'s priority and the LLM has no CPU budget.'}
            </p>
          </div>
          <div className="clockrow">
            <b className="num">{st.t.toFixed(1)} s</b>
            <button className="btn small" onClick={() => send({ cmd: 'toggle' })}>{st.playing ? 'Pause' : 'Play'}</button>
          </div>
          <div>
            <h3 style={{ fontSize: 20, marginBottom: 4 }}>Jump to a moment</h3>
            <p style={{ color: 'var(--mute)', fontSize: 14, marginBottom: 10 }}>Click one; the replay goes there.</p>
            <AnimatedList
              items={items}
              selectOnHover={false}
              showGradients
              displayScrollbar={false}
              width="100%"
              maxHeight={420}
              theme="twinlane"
              accentColor="#FFD400"
              onItemSelect={(it) => send({ cmd: 'seek', t: Math.max(0, it.t) })}
              renderItem={(it) => (
                <div className="moment">
                  <time>{it.meta}</time>
                  <div><strong><span className="k" style={{ background: KIND[it.kind] || 'var(--mute)' }} />{it.title}</strong><span>{it.description}</span></div>
                </div>
              )}
            />
          </div>
          {next && <div className="tip">Next, at <b>{next.t.toFixed(1)} s</b>: {next.title}.</div>}
          <div className="tip">
            <b>What to watch.</b> The safety lane's deadline misses stay at 0 and its answers run at priority 30, its client's.
            The co-pilot's plans keep coming on their own CPU budget. At 38 s the whole service is killed: watch it come back.
          </div>
          <div className="tip">Keys in the replay: space plays and pauses, the arrows jump 5 s; click its timeline to go anywhere.</div>
        </aside>
      </div>
    </div>
  );
}
