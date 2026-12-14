'use client';
import { useEffect, useId, useState } from 'react';

/** A Mermaid diagram, drawn in the browser in Twinlane's colours. */
export function Mermaid({ chart, caption }: { chart: string; caption?: string }) {
  const id = useId().replace(/[^a-zA-Z0-9]/g, '');
  const [svg, setSvg] = useState('');
  const [error, setError] = useState('');

  useEffect(() => {
    let alive = true;
    import('mermaid').then(async ({ default: mermaid }) => {
      mermaid.initialize({
        startOnLoad: false,
        securityLevel: 'loose',
        theme: 'base',
        fontFamily: 'Barlow, Segoe UI, sans-serif',
        themeVariables: {
          darkMode: true,
          background: '#0b1015',
          fontSize: '15px',
          primaryColor: '#10161c',
          primaryTextColor: '#f3f5f6',
          primaryBorderColor: '#2b3540',
          secondaryColor: '#151d25',
          secondaryTextColor: '#f3f5f6',
          secondaryBorderColor: '#2b3540',
          tertiaryColor: '#0b1015',
          tertiaryTextColor: '#c7ced5',
          tertiaryBorderColor: '#1e2730',
          lineColor: '#8a949e',
          textColor: '#c7ced5',
          mainBkg: '#10161c',
          nodeBorder: '#2b3540',
          clusterBkg: '#0b1015',
          clusterBorder: '#2b3540',
          titleColor: '#f3f5f6',
          edgeLabelBackground: '#0b1015',
          actorBkg: '#10161c',
          actorBorder: '#2b3540',
          actorTextColor: '#f3f5f6',
          actorLineColor: '#2b3540',
          signalColor: '#c7ced5',
          signalTextColor: '#f3f5f6',
          labelBoxBkgColor: '#10161c',
          labelTextColor: '#f3f5f6',
          loopTextColor: '#c7ced5',
          noteBkgColor: '#ffd400',
          noteTextColor: '#05080b',
          noteBorderColor: '#ffd400',
          activationBkgColor: '#ffd400',
          activationBorderColor: '#ffd400',
          sequenceNumberColor: '#05080b',
          stateBkg: '#10161c',
          stateLabelColor: '#f3f5f6',
          transitionColor: '#8a949e',
          transitionLabelColor: '#c7ced5',
          compositeBackground: '#0b1015',
          altBackground: '#151d25',
        },
      });
      try {
        const { svg } = await mermaid.render(`m${id}`, chart);
        if (alive) setSvg(svg);
      } catch (e) {
        if (alive) setError(String(e));
      }
    });
    return () => {
      alive = false;
    };
  }, [chart, id]);

  return (
    <figure className="not-prose" style={{ margin: 0 }}>
      {error ? (
        <pre className="tl-mermaid" style={{ color: '#ff5a4e', whiteSpace: 'pre-wrap' }}>{error}</pre>
      ) : (
        <div className="tl-mermaid" role="img" aria-label={caption || 'diagram'} dangerouslySetInnerHTML={{ __html: svg }} />
      )}
      {caption && <figcaption style={{ marginTop: '-0.9rem', marginBottom: '1.5rem', color: '#8a949e', fontSize: '0.85rem', textAlign: 'center' }}>{caption}</figcaption>}
    </figure>
  );
}
