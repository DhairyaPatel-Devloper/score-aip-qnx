#!/usr/bin/env python3
"""Write the claat version of the codelab, for QNX's official codelabs.

QNX's codelabs (github.com/qnx/codelabs) are claat markdown: metadata, then
one "## Title" page per step with a "Duration: m:ss" line. Ours is
docs/CODELAB.md, checked by tools/check_codelab.py. This tool writes the
claat version from it, so the published copy is always the checked one:

- docs/codelab/claat_head.md: the metadata and the two opening pages that
  only the claat version has (overview, running it on QNX 8.0);
- then every step of docs/CODELAB.md from "## 1." on: "## N. Title"
  becomes "## Title" with the duration below, "## Recap" becomes "Recap and
  Next Steps", the check comments are dropped, and links relative to docs/
  become links to the files on GitHub.

  python3 tools/codelab_to_claat.py [-o out.md]

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BLOB = "https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/"

# minutes per step; a step not listed gets 3
DURATION = {1: 5, 2: 2, 3: 3, 4: 2, 5: 3, 6: 5, 7: 4, 8: 3, 9: 4, 10: 3, 11: 4, 12: 4, 13: 3, 14: 4, 15: 4, 16: 2}


def absolute(link, base="docs/"):
    """A link relative to docs/CODELAB.md, as a GitHub URL."""
    if re.match(r"^[a-z]+:|^#", link):
        return link
    path = os.path.normpath(os.path.join(base, link))
    return BLOB + path


def convert(text):
    out = []
    start = text.index("\n## 1. ")
    body = text[start + 1:]
    body = re.sub(r"^<!--\s*check:.*?-->\n", "", body, flags=re.M)
    for line in body.split("\n"):
        m = re.match(r"^## (\d+)\. (.*)$", line)
        if m:
            out.append("## " + m.group(2))
            out.append("Duration: %d:00" % DURATION.get(int(m.group(1)), 3))
            continue
        if line == "## Recap":
            out.append("## Recap and Next Steps")
            out.append("Duration: 1:00")
            continue
        line = re.sub(r"\]\(([^)]+)\)", lambda mm: "](" + absolute(mm.group(1)) + ")", line)
        out.append(line)
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("-o", "--out", help="write here (default: standard output)")
    a = ap.parse_args()
    head = open(os.path.join(ROOT, "docs", "codelab", "claat_head.md"), encoding="utf-8").read()
    text = open(os.path.join(ROOT, "docs", "CODELAB.md"), encoding="utf-8").read()
    result = head.rstrip("\n") + "\n\n" + convert(text).rstrip("\n") + "\n"
    if a.out:
        open(a.out, "w", encoding="utf-8").write(result)
    else:
        sys.stdout.write(result)
    return 0


if __name__ == "__main__":
    sys.exit(main())
