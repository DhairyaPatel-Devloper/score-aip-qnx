#!/usr/bin/env python3
"""website-kit-94 (Lights On) -> three Twinlane scenes: mind (status words and the question),
reveal (the mark lights, the Twinlane lockup, captions) and endcard (the lockup, the last line, the site)."""
import json, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
SRC = open(os.path.join(HERE, "..", "templates", "website-kit-94", "index.html")).read()
MARK = open(os.path.join(HERE, "..", "brand", "mark.svg")).read()

TOKENS = """@import url('../../brand/fonts.css');
:root {
  --canvas: #05080B; --status-dim: #46515C; --status-hi: #F3F5F6; --dot: #FFD400;
  --mark-off: #0B1015; --mark-off-rim: #1E2730; --mark-off-ink: #2B3540;
  --mark-a: #0B1015; --mark-b: #10161C; --on-mark: #05080B; --sheen: #FFD400;
  --wordmark: #F3F5F6; --caption: #C7CED5; --url: #8A949E; --cursor: #F3F5F6; --cursor-rim: #05080B;
  --sans: 'Barlow', sans-serif; --display: 'Barlow Condensed', sans-serif; --mono: 'JetBrains Mono', monospace;
  --w-heavy: 600; --w-head: 600; --w-body: 500; --tight: -0.01em; --r-mark: 40px;
}
"""


def lanes(left, right):
    return MARK.replace('fill="#FFD400"', f'fill="{left}"').replace('fill="#F3F5F6"', f'fill="{right}"') \
               .replace('width="64" height="64"', 'width="170" height="170"')


def build(name, content, timing, extra_css="", extra_build="", extra_render=""):
    s = SRC
    s = s.replace('<script src="https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js"></script>',
                  '<script src="../../brand/gsap.min.js"></script>\n    <script src="cues.js"></script>')
    s = s.replace("</style>", """
      .big { font-family: var(--display); letter-spacing: -0.005em; }
      .kitline { font-family: var(--sans); letter-spacing: 0; }
      .mface svg { display: block; }
      .honest { position: absolute; left: 0; width: 1920px; top: 1036px; text-align: center; font-family: var(--mono); font-size: 19px; line-height: 26px; letter-spacing: 0.03em; white-space: nowrap; color: #5B6670; }
""" + extra_css + "\n    </style>", 1)
    s = re.sub(r"const CONTENT = \{.*?\n        \}\n", "const CONTENT = " + json.dumps(content, indent=2) + "\n", s, count=1, flags=re.S)
    s = re.sub(r"const DUR = 10\.7\n        const T = \{.*?\n        \}\n", timing, s, count=1, flags=re.S)
    # the mark: two lanes, dark until they light from the bottom up
    s = s.replace("const mOff = el(mark, 'mface', '', esc(CONTENT.mark)); mOff.id = 'mOff'",
                  f"const mOff = el(mark, 'mface', '', {json.dumps(lanes('#1E2730', '#1E2730'))}); mOff.id = 'mOff'")
    s = s.replace("const mOn = el(mark, 'mface', '', esc(CONTENT.mark)); mOn.id = 'mOn'",
                  f"const mOn = el(mark, 'mface', '', {json.dumps(lanes('#FFD400', '#F3F5F6'))}); mOn.id = 'mOn'")
    # the status scan keeps sweeping while a word holds
    s = s.replace("const n = w.ch.length, k = ((t - t0 - 0.05) / 0.48) * (n + 3) - 1.5",
                  "const n = w.ch.length, k = ((((t - t0 - 0.05) / 0.48) % 2.6) * (n + 3)) - 1.5")
    s = s.replace("        cursor.id = 'cursor'\n", "        cursor.id = 'cursor'\n" + extra_build, 1)
    s = s.replace("          url.style.opacity = ku; url.style.transform = `translateY(${(1 - ku) * 12}px)`\n",
                  "          url.style.opacity = ku; url.style.transform = `translateY(${(1 - ku) * 12}px)`\n" + extra_render, 1)
    s = s.replace('data-duration="10.7"', 'data-duration="30"')
    d = os.path.join(HERE, name)
    os.makedirs(d, exist_ok=True)
    open(os.path.join(d, "index.html"), "w").write(s)
    open(os.path.join(d, "tokens.css"), "w").write(TOKENS)
    print("built", name)


def phrase_times(cue, phrases):
    """Where each phrase of one voiced line starts, by its share of the line's letters."""
    total = sum(len(p) for p in phrases)
    t0, t1 = cue
    out, acc = [], 0
    for p in phrases:
        out.append(round(t0 + (t1 - t0) * acc / total, 3))
        acc += len(p)
    return out


base = {"mark": "", "kitline": "Two AI models, one QNX computer", "wordmark": "Twinlane", "status": [],
        "ask": "", "markLine": "", "captions": [""], "url": ""}

# mind: the car's computer is busy; then the question
build("mind", dict(base, status=["navigating", "answering", "talking"], ask="What if the brake has to wait?"),
      """const DUR = window.SCENE.seconds
        const T = {
          words: [0.15, 1.85, 3.55], cut: 99, ask: window.CUES.mind2[0],
          markLine: 99, cursor: [99, 99.1], press: 99, light: [99, 99.1], lineOut: [99, 99.1],
          fly: [99, 99.1], slide: [99, 99.1], caps: [99], url: 99, sheens: [],
        }
""")

REVEAL_SRC = '\nr2 = next(l for l in rv["lines"] if l["id"] == "reveal2")\ncaps = ["Two AI models on one QNX computer, each in its own lane.", "The brake\'s lane has no queue.",\n        "The co-pilot\'s lane gets a fixed slice of one CPU,", "and no more."]\nct = phrase_times([r2["start"] - rv["start"], r2["end"] - rv["start"]], caps)\nbuild("reveal", dict(base, markLine="One computer. Two lanes.", captions=caps, url="Built on QNX OS 8.0"),\n      f"""const DUR = window.SCENE.seconds\n        const T = {{\n          words: [-9, -8.9, -8.8], cut: 0.0, ask: -9,\n          markLine: 0.12, cursor: [0.12, 0.6], press: 0.66, light: [0.72, 1.16], lineOut: [1.05, 1.25],\n          fly: [1.22, 1.66], slide: [1.42, 1.84], caps: {json.dumps(ct)}, url: {ct[0] + 0.6}, sheens: [2.6, 6.2, 9.8],\n        }}\n""")\n\n'
# reveal: the mark lights, Twinlane slides in, captions follow the second line
cue = json.load(open(os.path.join(HERE, "..", "timeline.json")))
rv = next((s for s in cue["scenes"] if s["id"] == "reveal"), None)
if rv is not None:
  exec(compile(REVEAL_SRC, "reveal", "exec"))

# endcard: the lockup in place, the last line, the site and the honest label
build("endcard", dict(base, captions=["The brake never waits."], url="twinlane.dualmindlab.tech"),
      """const DUR = 5.2
        const T = {
          words: [-9, -8.9, -8.8], cut: -6, ask: -9,
          markLine: -9, cursor: [-6, -5.9], press: -5.8, light: [-5.7, -5.6], lineOut: [-5.5, -5.4],
          fly: [-0.6, -0.1], slide: [-0.05, 0.4], caps: [0.35], url: 1.0, sheens: [0.9, 3.4],
        }
""", extra_css="""
      .nrow { position: absolute; left: 0; width: 1920px; top: 768px; display: flex; justify-content: center; gap: 22px; }
      .ntile { width: 372px; padding: 14px 22px 16px; border-radius: 14px; background: rgba(11,16,21,0.92); box-shadow: inset 0 0 0 1.5px #1E2730; text-align: left; box-sizing: border-box; }
      .ntile b { display: block; font-family: var(--display); font-weight: 600; font-size: 56px; line-height: 1; color: #F3F5F6; font-variant-numeric: tabular-nums; }
      .ntile b.y { color: #FFD400; } .ntile b.g { color: #31D07C; }
      .ntile span { display: block; margin-top: 6px; font-family: var(--mono); font-size: 16px; color: #8A949E; white-space: nowrap; }
""", extra_build="""        const honest = el(CAPS, 'honest', '', 'Simulated car and sensor  ·  QNX OS 8.0 in QEMU on a laptop  ·  a research prototype, not a certified safety system')
        const nrow = el(CAPS, 'nrow', '', '')
        const NT = [['g', '0 / 2,098', 'brake answers late'], ['', '0 / 100', 'preempted, QNX kernel trace'], ['y', '49 ms', 'back after a software crash'], ['', '26 / 26', 'steps on real QNX OS 8.0']].map(([c, v, l]) => el(nrow, 'ntile', '', `<b class="${c}">${v}</b><span>${l}</span>`))
""", extra_render="""          honest.style.opacity = eo3((t - 1.4) / 0.6)
          NT.forEach((e, i) => { const k = eo3((t - 0.85 - i * 0.12) / 0.5); e.style.opacity = Math.max(0, Math.min(1, k * 1.4)); e.style.transform = `translateY(${(1 - Math.max(0, Math.min(1, k))) * 16}px)` })
""")
