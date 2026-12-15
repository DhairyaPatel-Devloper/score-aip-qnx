#!/usr/bin/env python3
"""website-kit-128 (trigger dial) -> the dial scene: what the QNX kernel enforces, one stop per rule.
Each stop is 'trigger -> action' in the template's own grammar: every request -> a kernel deadline, the
co-pilot -> a 20% kernel budget, every model -> signed or refused, software dies -> the microkernel cleans up,
a fresh copy takes over, the brake is back in 49 ms. A hook maps the film's time onto the template's."""
import json, os
HERE = os.path.dirname(os.path.abspath(__file__))
s = open(os.path.join(HERE, "..", "templates", "website-kit-128", "index.html")).read()
D = os.path.join(HERE, "dial")
TOKENS = """@import url('../../brand/fonts.css');
@import url('fonts/fonts.css');
:root {
  --void: #05080B; --ground-top: #05080B; --ground: #0B1015; --ground-low: #10161C; --glow: #2A2610;
  --ring: #8A949E; --tick: #5B6670; --tick-dim: #1E2730; --etch: #3A4550; --light: #FFD400;
  --label: #F3F5F6; --label-dim: #AEB8C1; --on-void: #F3F5F6; --on-void-2: #8A949E;
  --mono: 'JetBrains Mono', ui-monospace, monospace; --sans: 'Barlow', sans-serif;
  --w-mono: 500; --w-body: 500; --w-head: 600; --track: 0.14em;
}
"""
CONTENT = {
    "etch": "QNX microkernel",
    "triggers": ["Kernel rules", "Kernel rules", "Kernel rules", "Kernel rules"],
    "actions": [["Every request", "Kernel deadline"], ["The co-pilot", "20% kernel budget"],
                ["Every model", "Signed, or refused"], ["Software dies", "Microkernel cleans up"],
                ["Software dies", "Fresh copy takes over"], ["The brake", "Back in 49 ms"]],
    "lockup": "Twinlane", "line": ["Two AI models", "one QNX computer"], "wordmark": "Twinlane",
    "site": "twinlane.dualmindlab.tech",
}
a = s.index("        const CONTENT = {"); b = s.index("        }\n", a) + len("        }\n")
s = s[:a] + "        const CONTENT = " + json.dumps(CONTENT, indent=2) + "\n" + s[b:]
s = s.replace('<script src="https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js"></script>',
              '<script src="../../brand/gsap.min.js"></script>')
assert "../../brand/gsap.min.js" in s
# the template's own clock, re-timed so each stop is in focus while the voice says it (scene seconds)
T_NEW = """        const T = {
          trig: [-3, -2.4, -1.8, 0.0],
          fire: [0.35, 1.15],
          actA: [1.15, 3.1],
          swing: [4.45, 5.15],
          actB: [5.15, 7.45, 9.25, 10.95],
          out: [13.3, 13.9],
          lock: [14.0, 15.0],
          line: [15.2, 16.0],
          brand: 16.2,
        }
"""
a = s.index("        const T = {"); b = s.index("        }\n", a) + len("        }\n")
s = s[:a] + T_NEW + s[b:]
HOOK = """
window.__render = (vt) => window.dispatchEvent(new CustomEvent('hf-seek', { detail: { time: vt } }))
"""
s = s.replace("</body>", "<script>" + HOOK + "</script>\n</body>")
open(os.path.join(D, "index.html"), "w").write(s)
open(os.path.join(D, "tokens.css"), "w").write(TOKENS)
print("built dial")
