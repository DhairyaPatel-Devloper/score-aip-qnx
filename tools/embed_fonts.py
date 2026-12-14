#!/usr/bin/env python3
"""Embed the dashboard's fonts into demo/drive_ui.html as data: URLs.

The page has to work with no network and from one file (served by the
target, or a replay saved by tools/make_replay.py), so the three faces it
uses are inlined between the `fonts:begin` and `fonts:end` markers. They
are Latin subsets of Barlow (SIL Open Font License 1.1, demo/fonts/OFL.txt),
about 15 KB each, made with:

  pyftsubset Barlow-Regular.ttf --flavor=woff2 --layout-features=tnum,kern,liga \\
      --unicodes=U+0020-007E,U+00A0,U+00B0,U+00B5,U+00D7,U+2013,U+2014,U+2018,U+2019,U+201C,U+201D,U+2026,U+2212,U+2192,U+2713

(the same for Barlow-SemiBold and BarlowCondensed-SemiBold). Run this, then
tools/embed_html.py, after changing a font.

SPDX-License-Identifier: Apache-2.0
"""
import base64
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FACES = (  # family, weight, file
    ("Barlow Condensed", 600, "BarlowCondensed-SemiBold.woff2"),
    ("Barlow", 400, "Barlow-Regular.woff2"),
    ("Barlow", 600, "Barlow-SemiBold.woff2"),
)


def block():
    out = ["<!-- fonts:begin (tools/embed_fonts.py; Barlow, SIL OFL 1.1, demo/fonts/OFL.txt) -->", "<style>"]
    for family, weight, name in FACES:
        b64 = base64.b64encode(open(os.path.join(ROOT, "demo", "fonts", name), "rb").read()).decode()
        lines = "\\\n".join(b64[i:i + 100] for i in range(0, len(b64), 100))
        out.append(f'@font-face {{ font-family: "{family}"; font-weight: {weight}; font-style: normal; '
                   f'font-display: block;\n  src: url("data:font/woff2;base64,{lines}") format("woff2"); }}')
    out += ["</style>", "<!-- fonts:end -->"]
    return "\n".join(out)


def main(path):
    html = open(path).read()
    pat = re.compile(r"<!-- fonts:begin.*?<!-- fonts:end -->", re.S)
    if not pat.search(html):
        sys.exit(f"embed_fonts: no fonts:begin/fonts:end markers in {path}")
    open(path, "w").write(pat.sub(lambda _: block(), html, count=1))
    print(f"embed_fonts: {len(FACES)} faces into {os.path.relpath(path, ROOT)}")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "demo", "drive_ui.html"))
