"""Twinlane's story pictures: the problem and the answer as cars and lanes.

Plain enough to read in a few seconds without knowing what an RTOS is:
the brake decision is a small yellow car, the LLM co-pilot's work is a
truck, the operating system decides whether they share a lane. Used by
tools/make_gallery.py and written to docs/img/story/ for the site and the
README by `python3 tools/illustrations.py`.

SPDX-License-Identifier: Apache-2.0
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from twinlane import (AMBER, ASPHALT, DISPLAY, GO, HAIR2, INK, INK2, MUTE, PAINT, ROOT, S1, STOP, TEXT,  # noqa: E402
                      esc)

ROADC = "#141c24"


def text(x, y, s, size=14, fill=INK2, anchor="start", weight=400, family=TEXT):
    return (f'<text x="{x:.1f}" y="{y:.1f}" font-family="{family}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}" text-anchor="{anchor}">{esc(s)}</text>')


def car(x, y, w=70, h=32, body=PAINT, glass="#0B1015"):
    """A car seen from above, nose to the right, top-left corner at (x, y)."""
    r = h * 0.34
    ww, wh = w * 0.17, h * 0.15
    wheels = "".join(f'<rect x="{wx:.1f}" y="{wy:.1f}" width="{ww:.1f}" height="{wh:.1f}" rx="2" fill="#3A4652"/>'
                     for wx in (x + w * 0.13, x + w * 0.68) for wy in (y - wh * 0.45, y + h - wh * 0.55))
    shadow = f'<rect x="{x + 3:.1f}" y="{y + 4:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{r:.1f}" fill="#000" opacity=".45"/>'
    body_p = (f'<rect x="{x:.1f}" y="{y:.1f}" width="{w:.1f}" height="{h:.1f}" rx="{r:.1f}" fill="{body}" '
              f'stroke="#000" stroke-opacity=".25" stroke-width="1"/>'
              f'<rect x="{x + w * .27:.1f}" y="{y + h * .2:.1f}" width="{w * .31:.1f}" height="{h * .6:.1f}" rx="{h * .12:.1f}" '
              f'fill="#FFFFFF" opacity=".16"/>')
    shield = (f'<path d="M{x + w * .60:.1f},{y + h * .16:.1f} L{x + w * .74:.1f},{y + h * .10:.1f} '
              f'L{x + w * .74:.1f},{y + h * .90:.1f} L{x + w * .60:.1f},{y + h * .84:.1f} Z" fill="{glass}" opacity=".85"/>')
    rear = (f'<path d="M{x + w * .14:.1f},{y + h * .14:.1f} L{x + w * .24:.1f},{y + h * .19:.1f} '
            f'L{x + w * .24:.1f},{y + h * .81:.1f} L{x + w * .14:.1f},{y + h * .86:.1f} Z" fill="{glass}" opacity=".7"/>')
    lights = (f'<rect x="{x + w - 4:.1f}" y="{y + h * .14:.1f}" width="3" height="{h * .18:.1f}" rx="1" fill="#FFF7C2"/>'
              f'<rect x="{x + w - 4:.1f}" y="{y + h * .68:.1f}" width="3" height="{h * .18:.1f}" rx="1" fill="#FFF7C2"/>')
    return f'<g>{shadow}{wheels}{body_p}{shield}{rear}{lights}</g>'


def truck(x, y, w=190, h=40, body=INK2, label=None, label_fill=ASPHALT):
    """A lorry seen from above, nose to the right."""
    tw = w * 0.76
    wh = h * 0.13
    wheels = "".join(f'<rect x="{wx:.1f}" y="{wy:.1f}" width="{w * .07:.1f}" height="{wh:.1f}" rx="2" fill="#3A4652"/>'
                     for wx in (x + w * .06, x + w * .16, x + w * .58, x + w * .84)
                     for wy in (y - wh * 0.4, y + h - wh * 0.6))
    shadow = f'<rect x="{x + 3:.1f}" y="{y + 4:.1f}" width="{w:.1f}" height="{h:.1f}" rx="6" fill="#000" opacity=".45"/>'
    ribs = "".join(f'<line x1="{x + tw * k / 9:.1f}" x2="{x + tw * k / 9:.1f}" y1="{y + 3:.1f}" y2="{y + h - 3:.1f}" '
                   f'stroke="#000" stroke-opacity=".12" stroke-width="1.5"/>' for k in range(1, 9))
    trailer = f'<rect x="{x:.1f}" y="{y:.1f}" width="{tw:.1f}" height="{h:.1f}" rx="5" fill="{body}"/>' + ribs
    cab = f'<rect x="{x + tw + 4:.1f}" y="{y + h * .06:.1f}" width="{w - tw - 4:.1f}" height="{h * .88:.1f}" rx="8" fill="{body}"/>'
    shield = (f'<rect x="{x + w - (w - tw) * .42:.1f}" y="{y + h * .18:.1f}" width="{(w - tw) * .22:.1f}" '
              f'height="{h * .64:.1f}" rx="3" fill="#0B1015" opacity=".8"/>')
    lab = text(x + tw / 2, y + h / 2 + 6, label, 17, label_fill, "middle", 600, DISPLAY) if label else ""
    return f'<g>{shadow}{wheels}{trailer}{cab}{shield}{lab}</g>'


def motion(x, y, h, n=3, colour=INK2):
    """Speed lines trailing behind something moving right; (x, y) is its tail."""
    return "".join(f'<line x1="{x - 12 - i * 3:.1f}" x2="{x - 40 - i * 10:.1f}" y1="{y + h * (i + 1) / (n + 1):.1f}" '
                   f'y2="{y + h * (i + 1) / (n + 1):.1f}" stroke="{colour}" stroke-width="2.5" stroke-linecap="round" '
                   f'opacity="{.7 - i * .18:.2f}"/>' for i in range(n))


def badge(cx, cy, kind, label=None, side="right"):
    """A round badge: 'late' (red clock), 'ok' (green tick), 'fault' (amber !)."""
    col = {"late": STOP, "ok": GO, "fault": AMBER}[kind]
    if kind == "late":
        icon = (f'<circle cx="{cx}" cy="{cy}" r="8" fill="none" stroke="{ASPHALT}" stroke-width="2.2"/>'
                f'<path d="M{cx},{cy - 5} L{cx},{cy} L{cx + 4},{cy + 2}" fill="none" stroke="{ASPHALT}" stroke-width="2.2" stroke-linecap="round"/>')
    elif kind == "ok":
        icon = f'<path d="M{cx - 6},{cy} L{cx - 2},{cy + 4} L{cx + 6},{cy - 5}" fill="none" stroke="{ASPHALT}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>'
    else:
        icon = text(cx, cy + 6, "!", 18, ASPHALT, "middle", 600, DISPLAY)
    out = f'<circle cx="{cx}" cy="{cy}" r="15" fill="{col}"/>{icon}'
    if label:
        tw = 8.2 * len(label) + 20
        x0 = cx + 22 if side == "right" else cx - 22 - tw
        out += (f'<rect x="{x0:.1f}" y="{cy - 14}" width="{tw:.1f}" height="28" rx="14" fill="{S1}" stroke="{col}" stroke-width="1.5"/>'
                + text(x0 + tw / 2, cy + 5, label, 15, INK, "middle", 600))
    return out


def limit_sign(cx, cy, label, r=24):
    """A round speed-limit sign: the co-pilot's CPU budget."""
    return (f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="#FFFFFF"/>'
            f'<circle cx="{cx}" cy="{cy}" r="{r - 3}" fill="none" stroke="#E53935" stroke-width="5"/>'
            + text(cx, cy + 6, label, 17, ASPHALT, "middle", 600, DISPLAY))


def hazard(cx, cy, s=26):
    return (f'<path d="M{cx},{cy - s * .62} L{cx + s * .6},{cy + s * .42} L{cx - s * .6},{cy + s * .42} Z" '
            f'fill="{AMBER}" stroke="{ASPHALT}" stroke-width="2" stroke-linejoin="round"/>'
            + text(cx, cy + s * .3, "!", s * .62, ASPHALT, "middle", 600, DISPLAY))


def road(x, y, w, lanes, lane_h=64, divider="solid", edge=INK):
    """A horizontal road; lanes counted top to bottom."""
    h = lanes * lane_h
    out = [f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="6" fill="{ROADC}"/>',
           f'<line x1="{x}" x2="{x + w}" y1="{y + 2}" y2="{y + 2}" stroke="{edge}" stroke-width="3" opacity=".7"/>',
           f'<line x1="{x}" x2="{x + w}" y1="{y + h - 2}" y2="{y + h - 2}" stroke="{edge}" stroke-width="3" opacity=".7"/>']
    for i in range(1, lanes):
        yy = y + i * lane_h
        if divider == "solid":
            out.append(f'<line x1="{x}" x2="{x + w}" y1="{yy}" y2="{yy}" stroke="{INK}" stroke-width="4"/>')
        else:
            out.append(f'<line x1="{x}" x2="{x + w}" y1="{yy}" y2="{yy}" stroke="{INK}" stroke-width="3" stroke-dasharray="22 18" opacity=".6"/>')
    return "".join(out)


def svg(w, h, body, label):
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" role="img" '
            f'aria-label="{esc(label)}">{body}</svg>')


# ------------------------------------------------------------- the pictures

def one_lane(w=520, h=270, title="On an ordinary operating system", caption="The brake decision waits behind the chatbot's work."):
    """The problem: one shared lane, the brake stuck behind the LLM."""
    ry = 92
    b = [text(0, 24, title, 22, INK, "start", 600, DISPLAY), road(0, ry, w, 1, 72)]
    b.append(truck(w - 250, ry + 15, 200, 42, INK2, "LLM co-pilot"))
    b.append(car(w - 340, ry + 20, 66, 32, PAINT))
    b.append(text(w - 307, ry - 14, "brake decision", 14, PAINT, "middle", 600))
    b.append(badge(w - 307, ry + 106, "late", "late, past 10 ms"))
    b.append(text(0, h - 8, caption, 15, MUTE))
    return svg(w, h, "".join(b), title + ": " + caption)


def two_lanes(w=520, h=270, title="With Twinlane on QNX", caption="The brake has its own lane; the co-pilot keeps to its limit."):
    """The answer: a lane each, the brake on time, the LLM on a budget."""
    ry = 60
    b = [text(0, 24, title, 22, INK, "start", 600, DISPLAY), road(0, ry, w, 2, 64)]
    # tl-car and tl-truck let the site move them (site/src/styles.css)
    b.append('<g class="tl-car">' + car(w - 120, ry + 16, 66, 32, PAINT) + motion(w - 120, ry + 16, 32, 3, PAINT)
             + text(w - 205, ry + 38, "brake decision", 14, PAINT, "end", 600) + '</g>')
    b.append('<g class="tl-truck">' + truck(70, ry + 64 + 12, 200, 42, INK2, "LLM co-pilot") + '</g>')
    b.append(limit_sign(310, ry + 64 + 33, "20%", 22))
    b.append(badge(w - 300, ry + 152, "ok", "on time, every time"))
    b.append(text(0, h - 8, caption, 15, MUTE))
    return svg(w, h, "".join(b), title + ": " + caption)


def crash(w=520, h=270, outage="64.5 ms"):
    """A crash in the co-pilot's lane does not stop the brake."""
    ry = 60
    b = [text(0, 24, "When the software crashes", 22, INK, "start", 600, DISPLAY), road(0, ry, w, 2, 64)]
    b.append(car(w - 120, ry + 16, 66, 32, PAINT))
    b.append(motion(w - 120, ry + 16, 32, 3, PAINT))
    b.append(truck(90, ry + 64 + 12, 200, 42, "#5B6773", "crashed", INK))
    b.append(hazard(330, ry + 64 + 33, 30))
    b.append(badge(16, ry + 152, "ok", f"restarted, back in {outage}"))
    b.append(text(0, h - 8, "The service restarts; the brake gets a safe answer meanwhile.", 15, MUTE))
    return svg(w, h, "".join(b), "When the software crashes: the service restarts and the brake keeps a safe answer")


def package(x, y, ok, label):
    col = GO if ok else STOP
    box = (f'<rect x="{x}" y="{y}" width="92" height="74" rx="8" fill="{S1}" stroke="{HAIR2}" stroke-width="1.5"/>'
           f'<path d="M{x},{y + 22} L{x + 92},{y + 22}" stroke="{HAIR2}" stroke-width="1.5"/>'
           f'<rect x="{x + 36}" y="{y}" width="20" height="74" fill="{PAINT if ok else "#5B6773"}" opacity=".9"/>')
    mark = (f'<circle cx="{x + 86}" cy="{y + 8}" r="15" fill="{col}"/>'
            + (f'<path d="M{x + 80},{y + 8} L{x + 84},{y + 12} L{x + 92},{y + 3}" fill="none" stroke="{ASPHALT}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>'
               if ok else
               f'<path d="M{x + 81},{y + 3} L{x + 91},{y + 13} M{x + 91},{y + 3} L{x + 81},{y + 13}" stroke="{ASPHALT}" stroke-width="3" stroke-linecap="round"/>'))
    return box + mark + text(x + 46, y + 100, label, 14, INK2, "middle", 600)


def signed(w=520, h=270):
    """Only signed models get in; a failed update goes back."""
    b = [text(0, 24, "A new model gets in only if it is signed", 22, INK, "start", 600, DISPLAY)]
    b.append(package(10, 70, True, "signed, checked"))
    b.append(package(150, 70, False, "forged or edited"))
    b.append(f'<path d="M300,107 L380,107" stroke="{INK2}" stroke-width="3" stroke-linecap="round"/>'
             f'<path d="M372,99 L382,107 L372,115" fill="none" stroke="{INK2}" stroke-width="3" stroke-linecap="round" stroke-linejoin="round"/>')
    b.append(car(400, 88, 100, 40, PAINT))
    b.append(text(450, 160, "the car", 14, INK2, "middle", 600))
    b.append(text(0, h - 8, "Tampered models are refused; a bad update rolls back.", 15, MUTE))
    return svg(w, h, "".join(b), "A new model gets in only if it is signed; tampered ones are refused")


def person(cx, cy, s=1.0, colour=STOP):
    """A pedestrian seen from above: head and shoulders."""
    return (f'<ellipse cx="{cx}" cy="{cy}" rx="{9 * s:.1f}" ry="{14 * s:.1f}" fill="{colour}"/>'
            f'<circle cx="{cx}" cy="{cy}" r="{6 * s:.1f}" fill="#FFE1D6"/>')


def sees(w=520, h=270):
    """What the brake model sees: a fan of beams, a pedestrian, BRAKE."""
    import math
    b = [text(0, 24, "What the brake model sees, 50 times a second", 22, INK, "start", 600, DISPLAY)]
    ry, rh = 50, 168
    b.append(f'<rect x="0" y="{ry}" width="{w}" height="{rh}" rx="6" fill="{ROADC}"/>')
    b.append(f'<line x1="0" x2="{w}" y1="{ry + 2}" y2="{ry + 2}" stroke="{INK}" stroke-width="3" opacity=".5"/>'
             f'<line x1="0" x2="{w}" y1="{ry + rh - 2}" y2="{ry + rh - 2}" stroke="{INK}" stroke-width="3" opacity=".5"/>')
    ox, oy = 96, ry + rh / 2
    px, py = 380, oy
    for i in range(23):
        a = math.radians(-30 + 60 * i / 22)
        hit_t = (px - ox) / math.cos(a)
        y_at = oy + hit_t * math.sin(a)
        if abs(y_at - py) < 16:
            b.append(f'<line x1="{ox}" y1="{oy}" x2="{px - 8:.1f}" y2="{y_at:.1f}" stroke="{STOP}" stroke-width="2" opacity=".9"/>')
        else:
            t = min((rh / 2 - 4) / abs(math.sin(a)) if math.sin(a) else 999, 420)
            ex, ey = ox + t * math.cos(a), oy + t * math.sin(a)
            b.append(f'<circle cx="{ex:.1f}" cy="{ey:.1f}" r="2.4" fill="{INK}" opacity=".85"/>')
    b.append(car(30, oy - 16, 66, 32, PAINT))
    b.append(person(px, py, 1.1, "#7F93A6"))
    b.append(f'<rect x="{w - 120}" y="{oy - 22}" width="104" height="44" fill="{STOP}"/>'
             + text(w - 68, oy + 9, "BRAKE", 26, ASPHALT, "middle", 600, DISPLAY))
    b.append(text(px, py + 36, "pedestrian", 13, INK2, "middle", 600))
    b.append(text(0, h - 8, "64 laser beams in, a decision out, within 10 ms.", 15, MUTE))
    return svg(w, h, "".join(b), "What the brake model sees: 64 beams, a pedestrian ahead, the decision BRAKE")


def main():
    out = os.path.join(ROOT, "docs", "img", "story")
    os.makedirs(out, exist_ok=True)
    for name, fn in (("one-lane", one_lane), ("two-lanes", two_lanes), ("crash", crash), ("signed", signed), ("sees", sees)):
        p = os.path.join(out, name + ".svg")
        doc = fn()
        doc = doc.replace("<svg ", f'<svg style="background:{ASPHALT}" ', 1)
        open(p, "w").write(doc + "\n")
        print("illustrations:", os.path.relpath(p, ROOT))


if __name__ == "__main__":
    main()
