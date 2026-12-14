#!/usr/bin/env python3
"""Draw the storyboard's diagram frames: 1920x1080 SVGs, and PNGs from them.

The scenes that explain the problem have no footage of their own: the
problem (scene 2), the updates (scene 3), what score-aip is (scene 4) and
the end card (scene 15). These frames give them pictures in the dashboard's
own colours, so the diagrams and the QNX footage look like one film.

  python3 video/frames/make_frames.py          # writes video/frames/<name>.svg and .png (needs rsvg-convert)

Fira Sans throughout; one hero and one accent colour per frame; no
gradients. The numbers on them are the ones the narration says.

SPDX-License-Identifier: Apache-2.0
"""
import os
import sys
import shutil
import subprocess
from xml.sax.saxutils import escape

HERE = os.path.dirname(os.path.abspath(__file__))
W, H = 1920, 1080
NIGHT, GLASS, RULE, INK, MUTE = "#0e1a24", "#122230", "#213649", "#d9e4ec", "#7f93a6"
GO, INFO, STOP, AMBER = "#3ddc97", "#4da3ff", "#ff4d4d", "#ffb000"
FONT = "Barlow"          # the Twinlane type (docs/BRAND.md); install it before rendering


def text(x, y, s, size=32, fill=INK, weight=400, anchor="start", extra=""):
    return (f'<text x="{x}" y="{y}" font-family="{FONT}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}" text-anchor="{anchor}" {extra}>{escape(s)}</text>')


def rect(x, y, w, h, fill=GLASS, stroke=RULE, sw=2, r=14, extra=""):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{r}" fill="{fill}" stroke="{stroke}" stroke-width="{sw}" {extra}/>'


def line(x1, y1, x2, y2, stroke=RULE, sw=2, extra=""):
    return f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{stroke}" stroke-width="{sw}" {extra}/>'


def arrow(x1, y1, x2, y2, color=MUTE, sw=3):
    return (f'<line x1="{x1}" y1="{y1}" x2="{x2}" y2="{y2}" stroke="{color}" stroke-width="{sw}" '
            f'marker-end="url(#head-{color[1:]})"/>')


def defs():
    heads = "".join(
        f'<marker id="head-{c[1:]}" viewBox="0 0 10 10" refX="9" refY="5" markerWidth="7" markerHeight="7" '
        f'orient="auto-start-reverse"><path d="M0,0 L10,5 L0,10 z" fill="{c}"/></marker>'
        for c in (MUTE, GO, INFO, STOP, AMBER, INK))
    return f"<defs>{heads}</defs>"


def frame(body, headline, source=None):
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">',
             defs(), f'<rect width="{W}" height="{H}" fill="{NIGHT}"/>']
    if headline:
        parts.append(text(120, 168, headline, size=68, weight=600))
    parts += body
    if source:
        wbox = 26 + 13.2 * len(source)
        parts.append(rect(120, 960, wbox, 52, fill="none", stroke=RULE, sw=2, r=26))
        parts.append(text(146, 994, source, size=24, fill=MUTE))
    parts.append("</svg>")
    return "\n".join(parts)


def problem():
    b = []
    x0, x1 = 300, 1620                       # 0 ms .. 100 ms
    ms = lambda t: x0 + (x1 - x0) * t / 100
    b.append(rect(220, 260, 1480, 640, r=24))                 # the one chip
    for i in range(16):                                       # its pins
        px = 290 + i * 90
        b.append(line(px, 236, px, 260, sw=6))
        b.append(line(px, 900, px, 924, sw=6))
    for i in range(6):
        py = 330 + i * 105
        b.append(line(196, py, 220, py, sw=6))
        b.append(line(1700, py, 1724, py, sw=6))
    b.append(text(300, 350, "Brake model: asks every 20 ms, needs the answer within 10 ms", size=30, fill=GO, weight=500))
    for t in (0, 20, 60, 80):
        b.append(rect(ms(t), 385, (x1 - x0) * 3 / 100, 70, fill=GO, stroke="none", r=6))
        b.append(line(ms(t + 10), 375, ms(t + 10), 465, stroke=GO, sw=2, extra='stroke-dasharray="6 6"'))
    b.append(line(ms(50), 375, ms(50), 465, stroke=GO, sw=2, extra='stroke-dasharray="6 6"'))
    # the 40 ms request (an outline: asked, not yet served) waits behind the co-pilot and answers at
    # 55 ms, after its 50 ms deadline
    b.append(rect(ms(40), 385, (x1 - x0) * 3 / 100, 70, fill="none", stroke=GO, sw=3, r=6))
    b.append(rect(ms(55), 385, (x1 - x0) * 3 / 100, 70, fill=STOP, stroke="none", r=6))
    b.append(text(ms(55), 505, "answered at 55 ms: late, so wrong", size=30, fill=STOP, weight=600))
    b.append(text(300, 590, "Co-pilot (a language model): wants the whole CPU", size=30, fill=INFO, weight=500))
    b.append(rect(ms(30), 620, ms(55) - ms(30), 70, fill=INFO, stroke="none", r=6))
    b.append(line(x0, 760, x1, 760, stroke=MUTE, sw=2))
    for t in range(0, 101, 20):
        b.append(line(ms(t), 752, ms(t), 768, stroke=MUTE, sw=2))
        b.append(text(ms(t), 806, f"{t} ms", size=26, fill=MUTE, anchor="middle"))
    b.append(text(960, 862, "one CPU, shared", size=28, fill=MUTE, anchor="middle"))
    return frame(b, "One chip. Two very different AIs.", "150+ ECUs in some premium cars · McKinsey")


def updates():
    b = []
    b.append(rect(120, 420, 360, 220))                                    # the update
    b.append(text(300, 498, "A model, version 1.1.0", size=34, weight=600, anchor="middle"))
    b.append(text(300, 546, "arrives over the air", size=28, fill=MUTE, anchor="middle"))
    b.append(text(300, 590, "as a signed package", size=28, fill=MUTE, anchor="middle"))
    b.append(arrow(480, 530, 690, 530))
    b.append(rect(700, 420, 420, 220, stroke=INK))                        # the check
    b.append(text(910, 498, "Checked before it runs", size=34, weight=600, anchor="middle"))
    b.append(text(910, 546, "Ed25519 signature", size=28, fill=MUTE, anchor="middle"))
    b.append(text(910, 590, "SHA-256 of every file", size=28, fill=MUTE, anchor="middle"))
    b.append(arrow(1120, 530, 1330, 530, color=GO))
    b.append(rect(1340, 430, 440, 200, stroke=GO))                        # verified
    b.append(text(1560, 515, "Verified: live", size=36, weight=600, fill=GO, anchor="middle"))
    b.append(text(1560, 562, "timed on this computer first", size=26, fill=MUTE, anchor="middle"))
    b.append(arrow(910, 640, 910, 750, color=STOP))
    b.append(rect(700, 760, 420, 130, stroke=STOP))                       # refused
    b.append(text(910, 818, "Forged or edited: refused", size=32, weight=600, fill=STOP, anchor="middle"))
    b.append(text(910, 862, "the old version keeps running", size=26, fill=MUTE, anchor="middle"))
    b.append(arrow(1560, 430, 1560, 362, color=AMBER))                    # health check fails
    b.append(text(1536, 410, "health check fails", size=26, fill=AMBER, anchor="end", weight=500))
    b.append(rect(1340, 240, 440, 112, stroke=AMBER))                     # rolled back
    b.append(text(1560, 292, "Rolled back to 1.0.0", size=32, weight=600, fill=AMBER, anchor="middle"))
    b.append(text(1560, 332, "the last approved version", size=26, fill=MUTE, anchor="middle"))
    return frame(b, "Authentic, or refused. Failed, then undone.", "UN Regulation No. 156 · EUR-Lex")


def what():
    b = []
    apps = [("Brake loop", "priority 30", GO), ("Co-pilot app", "priority 10", INFO), ("Infotainment app", "no safety ability", MUTE)]
    for i, (name, sub, c) in enumerate(apps):
        y = 290 + i * 180
        b.append(rect(120, y, 400, 130))
        b.append(rect(120, y, 10, 130, fill=c, stroke="none", r=4))
        b.append(text(160, y + 58, name, size=34, weight=600))
        b.append(text(160, y + 102, sub, size=28, fill=MUTE))
        b.append(arrow(520, y + 65, 690, 545 if i == 1 else (470 if i == 0 else 620), color=c))
    b.append(rect(700, 270, 440, 560, stroke=INK, sw=3))
    b.append(text(920, 360, "Twinlane", size=48, weight=600, anchor="middle"))
    b.append(text(920, 410, "/dev/score/aip", size=30, fill=MUTE, anchor="middle"))
    b.append(text(920, 452, "one QNX resource manager", size=28, fill=MUTE, anchor="middle"))
    b.append(line(740, 500, 1100, 500))
    for k, s in enumerate(["checks who is asking", "loads verified models", "enforces deadlines", "keeps a black box"]):
        b.append(text(920, 560 + k * 56, s, size=28, anchor="middle"))
    b.append(arrow(1140, 430, 1290, 400, color=GO))
    b.append(rect(1300, 290, 500, 220, stroke=GO))
    b.append(text(1330, 352, "Safety lane", size=36, weight=600, fill=GO))
    b.append(text(1330, 404, "served at the caller's priority", size=28))
    b.append(text(1330, 448, "deadline 10 ms, no queue", size=28, fill=MUTE))
    b.append(arrow(1140, 690, 1290, 700, color=INFO))
    b.append(rect(1300, 590, 500, 220, stroke=INFO))
    b.append(text(1330, 652, "QM lane", size=36, weight=600, fill=INFO))
    b.append(text(1330, 704, "SCHED_SPORADIC workers", size=28))
    b.append(text(1330, 748, "20% of a CPU, then background", size=28, fill=MUTE))
    b.append(text(120, 920, "Every model: a signed package. Register, verify, time it here, activate, roll back.",
                  size=30, fill=MUTE))
    return frame(b, "One service. Two lanes. Signed models.")


def close():
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.dirname(HERE)), "tools"))
    import make_brand                      # the logo, drawn as outlines (tools/make_brand.py)
    logo, _ = make_brand.lockup(os.path.expanduser("~/.fonts/Barlow-SemiBold.ttf"), 160, 262, 200, make_brand.LANE)
    b = [logo,
         text(166, 530, "On-time, signed AI that knows its limits, on QNX OS 8.0.", size=44),
         text(166, 610, "github.com/DhairyaPatel-Devloper/score-aip-qnx", size=40, fill=INFO, weight=500),
         text(166, 700, "Dhairya Patel and Harsh Bhanushali. The code is score-aip.", size=30, fill=MUTE),
         line(166, 830, 1754, 830),
         text(166, 890, "Research prototype: simulated car, small models trained for the demo, QNX OS 8.0 in QEMU, not certified.",
              size=26, fill=MUTE)]
    return frame(b, None)


def main():
    rsvg = shutil.which("rsvg-convert")
    for name, fn in (("problem", problem), ("updates", updates), ("what", what), ("close", close)):
        svg = os.path.join(HERE, f"{name}.svg")
        with open(svg, "w") as f:
            f.write(fn())
        if rsvg:
            subprocess.run([rsvg, "-w", str(W), "-h", str(H), "-o", os.path.join(HERE, f"{name}.png"), svg], check=True)
        print(f"{name}: {svg}" + (" and .png" if rsvg else " (no rsvg-convert: SVG only)"))


if __name__ == "__main__":
    main()
