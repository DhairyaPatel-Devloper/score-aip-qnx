#!/usr/bin/env python3
"""Write the Twinlane identity: mark, logo, social card, thumbnail, favicon.

  python3 tools/make_brand.py [--font-dir DIR]

Twinlane is the product name; the code, the commands and the repository
keep the name score-aip. The mark is a two-lane road seen from the driver's
seat: the edges run towards the horizon, the solid amber centre line is the
one the co-pilot never crosses, and the co-pilot's outer edge is dashed.
Colours are the drive dashboard's (demo/drive_ui.html), type is Barlow
(after the signs of California's highways; SIL Open Font License), drawn as
outlines so every file looks the same without the font installed.

Writes docs/brand/*.svg and *.png (PNGs with rsvg-convert).
"""
import argparse
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "docs", "brand")

NIGHT, GLASS, RULE = "#0E1A24", "#122230", "#213649"
LANE, MUTE, AMBER, GO = "#E8EEF2", "#7F93A6", "#FFB000", "#3DDC97"


def shaped_path(font_path, text, size, tracking=0.0):
    """SVG path data for text at `size` px, baseline at y=0, kerned by HarfBuzz."""
    import uharfbuzz as hb
    from fontTools.pens.svgPathPen import SVGPathPen
    from fontTools.pens.transformPen import TransformPen
    from fontTools.ttLib import TTFont

    blob = hb.Blob.from_file_path(font_path)
    face = hb.Face(blob)
    font = hb.Font(face)
    buf = hb.Buffer()
    buf.add_str(text)
    buf.guess_segment_properties()
    hb.shape(font, buf, {"kern": True, "liga": True})
    tt = TTFont(font_path)
    gs = tt.getGlyphSet()
    order = tt.getGlyphOrder()
    upm = tt["head"].unitsPerEm
    s = size / upm
    x = 0.0
    parts = []
    for info, pos in zip(buf.glyph_infos, buf.glyph_positions):
        pen = SVGPathPen(gs)
        gx = x + pos.x_offset * s
        gs[order[info.codepoint]].draw(TransformPen(pen, (s, 0, 0, -s, gx, -pos.y_offset * s)))
        parts.append(pen.getCommands())
        x += pos.x_advance * s + tracking * size
    width = x - tracking * size
    return " ".join(p for p in parts if p), width


def mark_group(x=0, y=0, size=64):
    """The mark in a size x size box at (x, y): night tile, two lanes."""
    k = size / 64.0
    def p(px, py):
        return f"{x + px * k:.2f},{y + py * k:.2f}"
    w = 4.4 * k
    return (
        f'<g>'
        f'<rect x="{x:.2f}" y="{y:.2f}" width="{size:.2f}" height="{size:.2f}" rx="{14 * k:.2f}" fill="{NIGHT}"/>'
        f'<path d="M{p(13, 54)} L{p(26, 11)}" stroke="{LANE}" stroke-width="{w:.2f}" stroke-linecap="round"/>'
        f'<path d="M{p(32, 56)} L{p(32, 9)}" stroke="{AMBER}" stroke-width="{6.2 * k:.2f}" stroke-linecap="round"/>'
        f'<path d="M{p(51, 54)} L{p(38, 11)}" stroke="{LANE}" stroke-width="{w:.2f}" stroke-linecap="round" '
        f'stroke-dasharray="{9 * k:.2f} {6.5 * k:.2f}"/>'
        f'</g>'
    )


def svg(w, h, body, bg=None):
    rect = f'<rect width="{w}" height="{h}" fill="{bg}"/>' if bg else ""
    return (f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">'
            f'{rect}{body}</svg>\n')


def lockup(font, x, y, mark, ink):
    """Mark plus wordmark; (x, y) is the mark's top-left. Returns (svg, width)."""
    size = mark * 0.67                       # cap height ~ half the mark
    d, ww = shaped_path(font, "Twinlane", size, tracking=0.01)
    base = y + mark * 0.5 + size * 0.35      # caps centred on the mark
    tx = x + mark * 1.25
    body = mark_group(x, y, mark) + f'<path transform="translate({tx:.2f},{base:.2f})" d="{d}" fill="{ink}"/>'
    return body, tx - x + ww


def road(w, h, cx, horizon, spread, color, width):
    """Faint perspective lane lines across a card, meeting at (cx, horizon)."""
    lines = []
    for i, dx in enumerate((-1.0, -0.33, 0.33, 1.0)):
        x0 = cx + dx * spread
        dash = ' stroke-dasharray="44 34"' if i in (1, 2) else ""
        lines.append(f'<path d="M{x0:.1f},{h + 10} L{cx + dx * 18:.1f},{horizon}" stroke="{color}" '
                     f'stroke-width="{width}" stroke-linecap="round"{dash}/>')
    return "".join(lines)


def write(name, text):
    with open(os.path.join(OUT, name), "w") as f:
        f.write(text)


def png(name, w=None):
    src = os.path.join(OUT, name)
    dst = src[:-4] + (f"-{w}" if w else "") + ".png"
    cmd = ["rsvg-convert", "-o", dst] + (["-w", str(w)] if w else []) + [src]
    subprocess.run(cmd, check=True)
    return dst


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--font-dir", default=os.path.expanduser("~/.fonts"))
    a = ap.parse_args()
    semi = os.path.join(a.font_dir, "Barlow-SemiBold.ttf")
    med = os.path.join(a.font_dir, "Barlow-Medium.ttf")
    for f in (semi, med):
        if not os.path.exists(f):
            sys.exit(f"make_brand: {f} missing (Barlow, github.com/jpt/barlow, fonts/ttf)")
    os.makedirs(OUT, exist_ok=True)

    write("twinlane-mark.svg", svg(64, 64, mark_group()))

    body, lw = lockup(semi, 0, 0, 64, LANE)
    W = int(lw + 4)
    write("twinlane-logo-dark.svg", svg(W, 64, body))
    body, _ = lockup(semi, 0, 0, 64, NIGHT)
    write("twinlane-logo-light.svg", svg(W, 64, body))

    # Social card 1200x630 and Devpost thumbnail 1200x800 (3:2): the road
    # runs under the logo, the claim in plain words beside it.
    for name, w, h in (("twinlane-card.svg", 1200, 630), ("twinlane-thumb.svg", 1200, 800)):
        horizon = h * 0.42
        bg = road(w, h, w * 0.86, horizon, w * 0.30, RULE, 6)
        lock, _ = lockup(semi, 88, h * 0.30, 112, LANE)
        l1, _ = shaped_path(med, "A safety AI that never waits,", 46)
        l2, _ = shaped_path(med, "beside an LLM co-pilot,", 46)
        l3, _ = shaped_path(med, "on one QNX computer.", 46)
        sub, _ = shaped_path(med, "Real-time AI for the software-defined car, on QNX OS 8.0", 26)
        y0 = h * 0.30 + 112 + 92
        text = (f'<path transform="translate(92,{y0:.1f})" d="{l1}" fill="{LANE}"/>'
                f'<path transform="translate(92,{y0 + 58:.1f})" d="{l2}" fill="{LANE}"/>'
                f'<path transform="translate(92,{y0 + 116:.1f})" d="{l3}" fill="{LANE}"/>'
                f'<path transform="translate(92,{y0 + 176:.1f})" d="{sub}" fill="{MUTE}"/>')
        write(name, svg(w, h, bg + lock + text, bg=NIGHT))

    made = [png("twinlane-mark.svg", 512), png("twinlane-mark.svg", 180), png("twinlane-mark.svg", 32),
            png("twinlane-logo-dark.svg", 1200), png("twinlane-logo-light.svg", 1200),
            png("twinlane-card.svg"), png("twinlane-thumb.svg")]
    for m in made:
        print("make_brand:", os.path.relpath(m, ROOT))


if __name__ == "__main__":
    main()
