#!/usr/bin/env python3
"""website-kit-150 (stat reel) -> the stats scene: QNX's own kernel trace (0 of 100 brake requests
preempted), then 275M+ vehicles run QNX. Only the count+pill and the line-chart number are used; a hook maps
the film's time onto those two parts of the template's clock."""
import json, os, shutil
HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, "..", "templates", "website-kit-150")
s = open(os.path.join(SRC, "index.html")).read()
D = os.path.join(HERE, "stats")
if os.path.isdir(os.path.join(SRC, "assets")) and not os.path.isdir(os.path.join(D, "assets")):
    shutil.copytree(os.path.join(SRC, "assets"), os.path.join(D, "assets"))
TOKENS = """@import url('../../brand/fonts.css');
:root {
  --black: #05080B; --dark: #0B1015; --dark-2: #10161C; --paper: #0B1015; --paper-warm: #10161C;
  --tint-lime: #14180C; --tint-sky: #0E1820; --flash: #0B1015; --flash-2: #0B1015;
  --ink: #F3F5F6; --ink-2: #AEB8C1; --ink-3: #46525E; --on-dark: #F3F5F6; --on-dark-2: #8A949E;
  --lime: #FFD400; --lime-hi: #FFD400; --lime-line: #FFD400; --on-lime: #05080B;
  --magenta: #FF5A4E; --magenta-hi: #FF5A4E;
  --grid: #1E2730; --dash-off: #2B3540; --skel-dark: #1E2730; --skel-light: #2B3540;
  --card-sage: #10161C; --card-rose: #10161C; --card-sand: #10161C; --card-cool: #10161C;
  --chip: #F3F5F6; --chip-edge: #2B3540; --shadow: #000000;
  --wide: 'Barlow Condensed', 'Barlow', sans-serif; --serif: 'Barlow', sans-serif; --sans: 'Barlow', sans-serif;
  --stretch: 100%; --w-heavy: 600; --w-head: 600; --w-mid: 600; --w-body: 500; --tight: -0.01em;
  --r-pill: 64px; --r-card: 18px; --r-tile: 24px;
}
"""
rep = [
    ("count: { to: 600, suffix: '+', ghost: 'DEV HOURS' },", "count: { to: 100, suffix: '', ghost: 'BRAKE REQUESTS' },"),
    ("pill: { label: 'getdesign.md', value: '600+', caption: 'Dev hours saved' },",
     "pill: { label: 'QNX kernel trace', value: '0 / 100', caption: 'Brake requests preempted' },"),
    ("line: { value: '20+', caption: 'Agent skills', side: 'Built for AI coding tools' },",
     "line: { value: '275M+', caption: 'Vehicles run QNX', side: 'BlackBerry QNX, Dec 2025' },"),
    ('<script src="https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js"></script>', '<script src="../../brand/gsap.min.js"></script>'),
]
for a, b in rep:
    assert a in s, a
    s = s.replace(a, b)
HOOK = """
(() => {
  // film time -> template time: the count and pill on the first line, then the line-chart number on the second
  const MAP = [[0, 0], [0.3, 0.05], [1.9, 0.95], [2.3, 1.3], [3.0, 1.95], [6.25, 2.85], [6.251, 15.98], [7.4, 16.3], [8.4, 16.65], [10.0, 17.7], [12.4, 18.0]]
  const remap = (t) => { if (t <= MAP[0][0]) return MAP[0][1]; for (let i = 1; i < MAP.length; i++) if (t <= MAP[i][0]) { const [a, A] = MAP[i - 1], [b, B] = MAP[i]; return A + (B - A) * (t - a) / (b - a) } return MAP[MAP.length - 1][1] }
  window.__render = (vt) => window.dispatchEvent(new CustomEvent('hf-seek', { detail: { time: remap(vt) } }))
})()
"""
s = s.replace("</body>", "<script>" + HOOK + "</script>\n</body>")
open(os.path.join(D, "index.html"), "w").write(s)
open(os.path.join(D, "tokens.css"), "w").write(TOKENS)
print("built stats")
