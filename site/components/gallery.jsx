'use client';
// The gallery: the pictures made by tools/make_gallery.py, full size on click.
import { useRef, useState } from 'react';
import { Footer, fmt } from '@/components/ui';
import D from '@/lib/gen/data';

const PICS = [
  ['01-twinlane', 'Twinlane: a safety AI and an LLM co-pilot on one QNX OS 8.0 computer.'],
  ['02-the-problem', 'The problem: on an ordinary operating system the brake decision waits behind the LLM.'],
  ['03-when-things-break', 'A crash, a frozen service, forged models: the brake keeps going.'],
  ['04-dashboard', 'The live dashboard, served by the QNX target.'],
  ['05-every-result', 'Every result of the QNX run on one chart, each against its limit.'],
  ['06-on-time', `Every one of the ${fmt(D.drive.n)} brake answers of the drive against its 10 ms deadline.`],
  ['07-faults', 'The drive, with every fault that was injected.'],
  ['08-how-it-works', 'How it works: one QNX resource manager, two lanes, every QNX API labelled.'],
  ['09-why-qnx', 'Why QNX: nine kernel mechanisms and what each measured.'],
  ['10-qnx-vs-linux', 'The same code on QNX and on Linux.'],
  ['11-model-lifecycle', 'Every new model is signed, verified, timed, shadowed, monitored, and can roll back.'],
  ['12-try-it', 'Try it in one command.'],
];

export function Gallery() {
  const dlg = useRef(null);
  const [open, setOpen] = useState(null);
  const show = (p) => { setOpen(p); dlg.current?.showModal(); };
  return (
    <div className="tl">
      <main className="wrap">
        <div className="page-head">
          <div className="eyebrow">Gallery</div>
          <h1 style={{ fontSize: 'clamp(40px, 5vw, 64px)' }}>The story in twelve pictures</h1>
          <p className="lede">Every number in them is read from the QNX run by tools/make_gallery.py. Click one for full size.</p>
        </div>
        <div className="gal">
          {PICS.map(([f, cap]) => (
            <figure key={f}>
              <img src={`/gallery/${f}.png`} alt={cap} loading="lazy" onClick={() => show(f)} />
              <figcaption>{cap}</figcaption>
            </figure>
          ))}
        </div>
        <dialog className="lightbox" ref={dlg} onClick={() => dlg.current?.close()}>
          {open && <img src={`/gallery/${open}.png`} alt="" />}
        </dialog>
        <div style={{ height: 80 }} />
      </main>
      <Footer />
    </div>
  );
}
