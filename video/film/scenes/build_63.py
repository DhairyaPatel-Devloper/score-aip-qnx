#!/usr/bin/env python3
"""website-kit-63 (Day One Reel) -> the title scene: a terminal runs ./twinlane qnx and lists what each lane
gets, the manifesto says what Twinlane is, then the counts: 2,098 brake answers with 0 late (and the other
results as pills), and 49 ms back after a software crash. A hook maps the narration's time onto the reel."""
import json, os
HERE = os.path.dirname(os.path.abspath(__file__))
s = open(os.path.join(HERE, "..", "templates", "website-kit-63", "index.html")).read()
D = os.path.join(HERE, "title63")
TOKENS = """@import url('../../brand/fonts.css');
@import url('fonts/fonts.css');
:root {
  --primary: #FFD400; --on-primary: #05080B; --rose: #FF9F1C; --rose-deep: #E07A00;
  --footer: #05080B; --floor: #0B1015; --haze: #12232F; --panel: #0B1015; --panel-2: #10161C;
  --on-dark: #F3F5F6; --on-dark-2: #C7CED5; --on-dark-3: #8A949E; --pearl-hi: #FFFFFF; --pearl-lo: #8A949E;
  --line: #1E2730; --canvas-soft: #F3F5F6; --control-border: #2B3540; --flash: #C7CED5;
  --ok: #31D07C; --red: #FF5A4E; --amber: #FFD400;
  --sans: 'Barlow', sans-serif; --mono: 'JetBrains Mono', monospace;
  --w-head: 600; --w-heavy: 600; --w-mid: 600; --w-body: 500; --tight: -0.02em; --track: 0.2em;
  --r-card: 14px; --r-pill: 100px;
}
"""
CONTENT = {
  "mark": "TL", "wordmark": ["Twin", "lane"],
  "hud": {"brand": "TWINLANE", "title": "TWO AI MODELS, ONE QNX COMPUTER", "site": "TWINLANE.DUALMINDLAB.TECH"},
  "chapters": ["WHAT IT IS", "THE DRIVE", "RECOVERY", "KERNEL TRACE", "TEST STEPS", "REAL QNX", "PROOF", "LANES", "QNX", "TWINLANE"],
  "boot": {"title": "~/score-aip-qnx · QNX OS 8.0 in QEMU", "command": "./twinlane qnx",
           "rows": [["brake AI", "priority 30 · no queue"], ["co-pilot LLM", "20% CPU budget"], ["models", "signed · verified"], ["crash", "supervisor restarts it"], ["drive", "recorded on QNX"]]},
  "manifesto": {"kicker": ["[ WHAT WE BUILT ]", "QNX OS 8.0"], "lines": ["Twinlane: a brake AI", "and a chatty co-pilot on", "one QNX computer."], "underline": "one QNX",
                "list": "EACH IN ITS OWN LANE · NO QUEUE · A FIXED CPU BUDGET"},
  "hours": {"kicker": ["BRAKE ANSWERS", "ONE 42 S DRIVE ON QNX"], "value": 2098, "suffix": "", "sub": "brake answers. 0 late.",
            "pills": [["0 / 100", "preempted, kernel trace"], ["26 / 26", "test steps pass"], ["30", "priority, served"]]},
  "skills": {"kicker": ["RECOVERY", "AFTER A SOFTWARE CRASH"], "value": 49, "suffix": " ms", "sub": "and the brake is back.", "grid": "TICKS", "glyph": "↻",
             "tools": [["restart", "supervisor restarts it"], ["shield", "model from the verified store"], ["chip", "QNX frees what it held"], ["clock", "2 fail-safe frames"]]},
  "templates": {"kicker": ["KERNEL TRACE", "QNX TRACELOGGER"], "value": 0, "sub": "of 100 brake requests preempted.", "list": "SAFETY JOBS 100 · PREEMPTED 0 · LLM ON CPU 1"},
  "stack": {"kicker": ["TEST STEPS", "ONE COMMAND"], "value": 26, "sub": "of 26 steps pass on QNX OS 8.0.", "list": "BUILD · BOOT · SERVE · DRIVE · CRASH · TRACE"},
  "pay": {"kicker": ["REAL", "QNX OS 8.0"], "big": "Real QNX.", "sub": "Recorded, not simulated.", "badge": ["REAL", "RUN"]},
  "seo": {"kicker": ["RESULTS", "IN THE REPO"], "big": "Every result", "sub": "Committed with the code.", "query": "results/qnx-20261214-2025", "results": [["summary.txt", "26/26"], ["drive_trace.jsonl", "2,098"], ["kernel_trace.md", "0/100"]]},
  "words": {"foot": "WHAT THE KERNEL ENFORCES", "list": [["NO QUEUE", "field"], ["BUDGET", "outline"], ["DEADLINES", "hot"], ["SIGNED", "pearl"], ["RESTART", "field"], ["QNX", "outline"]], "last": "SAFE."},
  "tools": {"rows": [["brake AI", "co-pilot LLM", "QNX OS 8.0", "QEMU", "qcc"], ["priority 30", "20% budget", "10 ms deadline", "signed models"], ["2,098 answers", "0 late", "49 ms", "26 / 26"]],
            "big": "0 late", "title": "The brake never waits.", "sub": "Two AI models on one QNX computer."},
  "end": {"stats": ["0 OF 2,098 LATE", "BACK IN 49 MS", "26 / 26 STEPS"], "tagline": "The brake never waits.", "url": "TWINLANE.DUALMINDLAB.TECH"},
}
a = s.index("        const CONTENT = {"); b = s.index("        }\n", a) + len("        }\n")
s = s[:a] + "        const CONTENT = " + json.dumps(CONTENT, indent=2, ensure_ascii=False) + "\n" + s[b:]
s = s.replace('<script src="https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js"></script>', '<script src="../../brand/gsap.min.js"></script>\n    <script src="cues.js"></script>')
assert "../../brand/gsap.min.js" in s
HOOK = """
(() => {
  // the narration's time -> the reel's time: the boot and the manifesto under the first line,
  // the 2,098 count and its pills under "two thousand and ninety-eight", 49 ms under "forty-nine milliseconds"
  const C = window.CUES || {}, A = (C.title1 || [0.3, 9.37]), B = (C.title2 || [9.62, 19.44])
  const MAP = [[0, 0], [A[0] + 2.3, 2.0], [B[0] - 0.62, 3.28], [B[0] + 0.18, 3.72], [B[0] + 2.8, 4.5], [B[0] + 4.8, 5.28], [B[0] + 5.1, 5.52],
               [B[0] + 5.4, 5.6], [B[0] + 9.0, 6.5], [B[0] + 9.8, 6.9], [B[0] + 10.6, 7.05]]
  const remap = (t) => { if (t <= MAP[0][0]) return MAP[0][1]; for (let i = 1; i < MAP.length; i++) if (t <= MAP[i][0]) { const [a, X] = MAP[i - 1], [b, Y] = MAP[i]; return X + (Y - X) * (t - a) / (b - a) } return MAP[MAP.length - 1][1] }
  window.__render = (vt) => window.dispatchEvent(new CustomEvent('hf-seek', { detail: { time: remap(vt) } }))
})()
"""
s = s.replace("</body>", "<script>" + HOOK + "</script>\n</body>")
s = s.replace('data-duration="15"', 'data-duration="60"')
open(os.path.join(D, "index.html"), "w").write(s)
open(os.path.join(D, "tokens.css"), "w").write(TOKENS)
print("built title63")
