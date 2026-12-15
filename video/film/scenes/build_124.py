#!/usr/bin/env python3
"""website-kit-124 (Chalk Lattice) -> the first half of the problem scene: dots that become one computer,
then a chalk graph of everything that computer now runs, with the brake AI and the co-pilot side by side.
Rendered with a time map (render.py --map) so only the words and the look change, not the motion."""
import json, os, re
HERE = os.path.dirname(os.path.abspath(__file__))
s = open(os.path.join(HERE, "..", "templates", "website-kit-124", "index.html")).read()
D = os.path.join(HERE, "problem")
TOKENS = """@import url('../../brand/fonts.css');
@font-face { font-family: 'Patrick Hand'; src: url('fonts/patrick-hand-latin.woff2') format('woff2'); font-display: block; }
:root {
  --board: #0B1015; --board-deep: #070B0F; --board-lift: #121921;
  --dust: rgba(255, 255, 255, 0.045); --grid-line: rgba(255, 255, 255, 0.06);
  --chalk: #F3F5F6; --chalk-dim: #6E7A86; --line: #C7CED5; --key: #AEB8C1; --value: #F3F5F6;
  --green: #31D07C; --orange: #FF9F1C; --pink: #FF5A4E; --purple: #AEB8C1; --yellow: #FFD400;
  --edge-a: #3B6E95; --edge-b: #46525E; --chip: #F3F5F6; --chip-edge: rgba(0, 0, 0, 0.12);
  --paper: #F3F5F6; --ink: #05080B; --end-sub: #46525E;
  --sans: 'Barlow', system-ui, sans-serif; --mono: 'JetBrains Mono', ui-monospace, monospace; --hand: 'Patrick Hand', cursive;
  --w-title: 500; --w-mark: 600; --fs-title: 128px; --fs-note: 56px; --fs-hand: 38px; --fs-meta: 22px; --fs-svc: 22px;
  --fs-mark: 132px; --fs-url: 38px;
}
"""
content_patch = {
    "title": ["100+ computers", "become a few"],
    "stack_note": "now one computer",
    "services": [["brakes", "Brakes"], ["steering", "Steering"], ["camera", "Cameras"], ["radar", "Radar"],
                 ["airbag", "Airbags"], ["brakeai", "Brake AI"], ["copilot", "Co-pilot LLM"], ["dash", "Dashboard"],
                 ["nav", "Navigation"], ["voice", "Voice"], ["climate", "Climate"]],
    "tri": [5, 6, 5],
    "meta": [["Layer", "Central computer"], ["Source", "McKinsey and GSA, 2023"], ["New", "an LLM co-pilot"]],
}
s = s.replace('<script src="https://cdn.jsdelivr.net/npm/gsap@3.14.2/dist/gsap.min.js"></script>',
              '<script src="../../brand/gsap.min.js"></script>')
s = s.replace("title: ['Website', 'Starter Kit'],", "title: " + json.dumps(content_patch["title"]) + ",")
s = s.replace("note: '11 stack services',", "note: " + json.dumps(content_patch["stack_note"]) + ",")
s = re.sub(r"services: \[\n.*?\n            \],\n            tri: \[0, 4, 7\],",
           "services: " + json.dumps(content_patch["services"]) + ",\n            tri: " + json.dumps(content_patch["tri"]) + ",",
           s, count=1, flags=re.S)
s = s.replace("meta: [['Layer', 'Stack services'], ['Note', 'Already wired in'], ['Auth', 'Supabase']],",
              "meta: " + json.dumps(content_patch["meta"]) + ",")
s = s.replace('data-duration="30"', 'data-duration="60"')
# keep the second title word clear of the caption band, and the ring graph clear of it too
s = s.replace("tB = el(S0, 'tword', 'top:858px')", "tB = el(S0, 'tword', 'top:690px')")
s = s.replace("gcy = lerp(lerp(CY, 560, move), CY, back)", "gcy = lerp(lerp(CY, 512, move), CY, back)")
s = s.replace("const R = lerp(lerp(190 * grow, 360, move), 16, back)", "const R = lerp(lerp(190 * grow, 300, move), 16, back)")
assert "top:690px" in s and "512, move" in s and "300, move" in s
# the bold link is brand yellow; red stays for failures (LATE, RESET)
s, n = re.subn(r"(TRI = .*?stroke: )'var\(--pink\)'", r"\1'var(--yellow)'", s, count=1)
assert n == 1
# our own clock: video time -> template time, plus chalk notes the template does not have
HOOK = open(os.path.join(HERE, "problem_hook.js")).read()
s = s.replace("</body>", "<script>" + HOOK + "</script>\n</body>")
open(os.path.join(D, "index.html"), "w").write(s)
open(os.path.join(D, "tokens.css"), "w").write(TOKENS)
print("built problem (chalk graph)")
