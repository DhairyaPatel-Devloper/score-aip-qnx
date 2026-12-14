'use client';
// The pieces the landing, demo and gallery pages share: the footer, a picture
// drawn from an SVG string, and the icons.
import { HugeiconsIcon } from '@hugeicons/react';
import D from '@/lib/gen/data';

export const Mark = ({ size = 22 }) => (
  <svg width={size} height={size} viewBox="0 0 64 64" aria-hidden="true">
    <path d="M6,58 L29,58 L30.6,6 L22,6Z" fill="#FFD400" />
    <path d="M35,58 L58,58 L42,6 L33.4,6Z" fill="#F3F5F6" />
  </svg>
);

export function Footer() {
  return (
    <footer className="site">
      <div className="wrap">
        <div>
          <b style={{ color: 'var(--ink)' }}>Twinlane</b>, by Dhairya Patel and Harsh Bhanushali, for the QNX Global
          Hackathon 2026. The code is <a href={D.repo}>score-aip</a>, open source under Apache-2.0.
        </div>
        <div>
          Every number here was measured: QNX OS 8.0 on x86_64 in QEMU with {D.run.accel === 'kvm' ? 'KVM' : 'TCG'}, {D.run.date}
          {' '}(<a href={`${D.repo}/tree/main/results/${D.run.name}`}>results/{D.run.name}</a>).
        </div>
      </div>
    </footer>
  );
}

// An SVG made by the generator (tools/twinlane.py, tools/illustrations.py).
export const Svg = ({ html, className = 'svgbox', label }) => (
  <div className={className} role={label ? 'img' : undefined} aria-label={label} dangerouslySetInnerHTML={{ __html: html }} />
);

export const Icon = ({ icon, size = 26, color = 'var(--ink2)' }) => (
  <span style={{ color, display: 'inline-flex', flex: 'none' }}><HugeiconsIcon icon={icon} size={size} strokeWidth={1.6} /></span>
);

export const fmt = (n, d = 0) => Number(n).toLocaleString('en-US', { minimumFractionDigits: d, maximumFractionDigits: d });
