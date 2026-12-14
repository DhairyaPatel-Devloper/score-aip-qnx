// Write the icons the gallery pictures use (tools/make_gallery.py) as plain
// SVG strings to tools/icons.json, so the pictures need no Node. The icons
// are Hugeicons' free set (MIT, @hugeicons/core-free-icons).
//   cd site && node scripts/export-icons.mjs
import * as hi from '@hugeicons/core-free-icons';
import { writeFileSync } from 'node:fs';

const NAMES = ['Message01Icon', 'CpuIcon', 'Timer01Icon', 'Pulse01Icon', 'ChipIcon', 'SecurityCheckIcon',
  'SquareLock01Icon', 'File01Icon', 'Analytics01Icon', 'SignatureIcon', 'CheckmarkBadge01Icon', 'HourglassIcon',
  'ViewIcon', 'Radar01Icon', 'Undo02Icon', 'Alert02Icon', 'Package01Icon', 'Car01Icon', 'AiBrain01Icon',
  'DashboardBrowsingIcon', 'Database01Icon', 'Pulse02Icon', 'Cancel01Icon', 'CodeIcon', 'Github01Icon',
  'Book01Icon', 'Shield01Icon', 'Road01Icon', 'Steering' + 'Icon', 'Timer02Icon', 'Layers01Icon', 'Key01Icon'];
const attr = (k) => k.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase());
const out = {};
for (const n of NAMES) {
  const icon = hi[n];
  if (!icon) { console.error('no icon', n); process.exit(1); }
  const body = icon.map(([tag, a]) => '<' + tag + ' ' + Object.entries(a).filter(([k]) => k !== 'key')
    .map(([k, v]) => `${attr(k)}="${v}"`).join(' ') + '/>').join('');
  out[n.replace(/Icon$/, '')] = body;
}
writeFileSync(new URL('../../tools/icons.json', import.meta.url),
  JSON.stringify({ source: 'Hugeicons free icons (MIT), @hugeicons/core-free-icons', viewBox: '0 0 24 24', icons: out }, null, 1) + '\n');
console.log('export-icons:', Object.keys(out).length, 'icons to tools/icons.json');
