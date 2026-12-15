#!/usr/bin/env python3
"""website-kit-104 (Weigh the Build) -> the stakes scene: road deaths over the globe, three sourced fact
cards, then a table that grows one column per marked phrase: what a delay costs at 61 km/h."""
import json, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
s = open(os.path.join(HERE, "..", "templates", "website-kit-104", "index.html")).read()
D = os.path.join(HERE, "stakes")

TOKENS = """@import url('../../brand/fonts.css');
:root {
  --paper: #0B1015; --grid: #121921; --grid-dark: #0E141A;
  --primary: #FFD400; --primary-deep: #E6BF00; --primary-ink: #FFD400; --on-primary: #05080B;
  --sea: #18212A; --sea-deep: #222D37;
  --pill: #121921; --cell: #0F151B; --line: #24303A; --night: #05080B; --night-2: #121921;
  --ink: #F3F5F6; --ink-2: #AEB8C1; --ink-3: #8A949E; --on-dark: #F3F5F6; --on-dark-2: #8A949E;
  --green: #31D07C; --canvas-soft: #F3F5F6; --control-border: #2B3540;
  --sans: 'Barlow', sans-serif; --mono: 'JetBrains Mono', monospace;
  --w-head: 600; --w-heavy: 600; --w-body: 500; --tight: -0.005em; --r-pill: 10px; --r-card: 10px;
}
"""
CONTENT = {
    "question": "How many people die on the roads each year?",
    "reply": "1.19 million. Almost 1 in 4 was walking.",
    "facts": [
        {"q": "Does automatic braking help?", "a": "27% fewer pedestrian crashes",
         "rows": [["SOURCE", "IIHS, Cicchino 2022"], ["INJURIES", "30% fewer injury crashes"], ["LIMITS", "least proven in the dark"]],
         "logos": ["car", "walk", "shield"]},
        {"q": "Is it becoming the law?", "a": "Europe now, the US next",
         "rows": [["EU", "all new cars since July 2024"], ["US", "new cars from Sept 2029"], ["NOTE", "a delay to 2031 is proposed"]],
         "logos": ["law", "calendar", "globe"]},
        {"q": "What does it need?", "a": "A decision on time",
         "rows": [["DEADLINE", "10 ms for each decision"], ["RATE", "50 decisions a second"], ["AT 61 KM/H", "1.7 m every 0.1 s"]],
         "logos": ["clock", "chip", "gauge"]},
    ],
    "badge": "SOURCED",
    "statement": "",
    "list": {"title": "", "heads": ["", "", "", ""], "yes": "", "rows": []},
    "prompt": ["For each delay: ", ["how far it moves"], ", ", ["speed at the person"], ", ", ["stopped?"]],
    "compare": {
        "heads": ["AT 61 KM/H, DELAY", "CAR MOVES", "SPEED AT THE PERSON", "STOPPED"],
        "rows": [["10 ms, the deadline", "0.17 m", "stops in time", True], ["100 ms", "1.7 m", "stops in time", True],
                 ["1 second", "16.9 m", "34 km/h", False], ["a person, 1.1 s", "18.6 m", "38 km/h", False]],
    },
    "verdict": {"heads": ["", "", "", ""], "rows": [["", "", "", "", False], ["", "", "", "", True]]},
    "end": {"wordmark": "", "kit": "", "cycle": [""], "line": "", "url": ""},
}
TIMING = """const DUR = window.SCENE.seconds
        const C = window.CUES, s1 = C.stakes1[0], s2 = C.stakes2[0], s3 = C.stakes3[0], s4 = C.stakes4[0]
        const T = {
          q: [0.3, 1.8], reply: [s1 + 1.75, s1 + 2.05, s1 + 2.7], globeOut: [s2 - 0.45, s2 + 0.2],
          facts: [s2 - 0.35, s2 + 2.75, s3 - 0.15], factEnd: s3 + 2.7,
          stmt: [99, 99.5], dark: [99.6, 99.7], light: [99.8, 99.9],
          list: [99, 99.1], listOut: [99.2, 99.3],
          pbox: [s3 + 2.85, s3 + 3.4], plift: [s3 + 3.45, s3 + 3.85], prest: [s3 + 3.9, s4 + 1.4], cmpOut: [DUR - 0.45, DUR - 0.05],
          globeIn: [99, 99.5], vq: [99, 99.5], vt: 99.6, endIn: 99.7, wm: 99.8, kit: 99.85, line: 99.9, url: 99.95,
        }
"""
s = s.replace('<script src="https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js"></script>',
              '<script src="../../brand/gsap.min.js"></script>\n    <script src="cues.js"></script>')
s = re.sub(r"const CONTENT = \{.*?\n        \}\n\n", "const CONTENT = " + json.dumps(CONTENT, indent=1) + "\n\n", s, count=1, flags=re.S)
s = re.sub(r"const DUR = 30\n        const T = \{.*?\n        \}\n", TIMING, s, count=1, flags=re.S)
# our table: delay, distance, speed at the person, stopped or not
s = s.replace("const CW = [420, 350, 290, 550, 190]", "const CW = [430, 300, 470, 250]")
old = s[s.index("          const cells = CC.rows.map((r) => {"):s.index("          return { c, head, cells }")]
s = s.replace(old, """          const cells = CC.rows.map((r) => {
            const [delay, moved, speed, ok] = r
            let html = ''
            if (ci === 0) html = `<span style="font-weight:var(--w-head)">${esc(delay)}</span>`
            if (ci === 1) html = `<span>${esc(moved)}</span>`
            if (ci === 2) html = `<span style="color:${ok ? 'var(--ink-2)' : '#FF5A4E'};font-weight:${ok ? 500 : 600}">${esc(speed)}</span>`
            if (ci === 3) html = `${box(ok)}<span style="color:${ok ? 'var(--ink)' : '#FF5A4E'}">${ok ? 'yes' : 'no'}</span>`
            return el(c, 'k', '', html)
          })
""")
# a red outline on the 1 second row while it is spoken, and a source line under each part
s = s.replace("        /* ── 6 · the verdict over the globe ── */", """        const rowhl = el(grow, 'hl', 'height:80px;border-color:#FF5A4E;left:0;right:0'); rowhl.id = 'rowhl'
        const note = el(TXT, 'abs nw mono', 'left:0;width:1920px;text-align:center;top:1040px;font-size:18px;letter-spacing:0.04em;color:#6E7A86')
        const NOTES = [[0, s2 - 0.2, 'WHO, Global status report on road safety 2023 (2021 data)'],
                       [s2 - 0.2, s3 + 2.8, 'IIHS (Cicchino, 2022)  ·  NHTSA, FMVSS No. 127 (2024)  ·  EU Regulation 2019/2144'],
                       [s3 + 2.8, 99, 'Illustrative: 61 km/h, braking at 7 m/s\\u00b2 on a dry road, brake build-up not counted']]
        /* ── 6 · the verdict over the globe ── */""")
s = s.replace("          /* 6 · the verdict: the question types again over the globe, two rows answer it */", """          {
            const n = NOTES.find(([a, b]) => t >= a && t < b)
            note.textContent = n ? n[2] : ''
            note.style.opacity = n ? clamp((t - n[0]) / 0.4) * clamp((n[1] - t) / 0.3) : 0
            const kh = clamp((t - (s4 - 0.1)) / 0.25)
            rowhl.style.display = kh > 0 ? 'block' : 'none'
            rowhl.style.top = (58 + 80 * 2) + 'px'
            rowhl.style.opacity = kh
          }
          /* 6 · the verdict: the question types again over the globe, two rows answer it */""")
s = s.replace('data-duration="30"', 'data-duration="60"')
os.makedirs(D, exist_ok=True)
open(os.path.join(D, "index.html"), "w").write(s)
open(os.path.join(D, "tokens.css"), "w").write(TOKENS)
print("built stakes")
