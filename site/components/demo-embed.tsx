/** The dashboard replaying the QNX run, inside a docs page. */
export function DemoEmbed({ t = 1, height = 640 }: { t?: number; height?: number }) {
  return (
    <figure className="not-prose" style={{ margin: '1.5rem 0' }}>
      <div style={{ position: 'relative', height, borderRadius: 14, overflow: 'hidden', border: '1px solid #2b3540', background: '#0b1015' }}>
        <iframe title="The dashboard replaying the QNX run" src={`/replay/qnx/?t=${t}`} loading="lazy"
                style={{ position: 'absolute', inset: 0, width: '100%', height: '100%', border: 0 }} />
      </div>
      <figcaption style={{ marginTop: 8, color: '#8a949e', fontSize: '0.85rem' }}>
        The real dashboard, replaying the drive recorded on QNX OS 8.0. Space plays and pauses; the arrows jump 5 s.
        Full screen: <a href="/demo">the drive demo</a>.
      </figcaption>
    </figure>
  );
}
