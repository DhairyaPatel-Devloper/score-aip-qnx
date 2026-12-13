#!/usr/bin/env python3
"""Bake a demo_drive trace into one self-contained replay page.

  make_replay.py trace.jsonl out.html [--label TEXT] [--every N]

The page is demo/drive_ui.html with the trace embedded: it plays the
recorded run on a loop, no server needed (GitHub Pages, an attachment, a
judge's laptop). --every N keeps every Nth frame to shrink the page.

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main() -> None:
    ap = argparse.ArgumentParser()
    ap.add_argument("trace")
    ap.add_argument("out")
    ap.add_argument("--label", default="")
    ap.add_argument("--every", type=int, default=1)
    a = ap.parse_args()
    frames = [json.loads(l) for l in open(a.trace) if l.startswith("{")]
    if not frames:
        raise SystemExit("no frames in " + a.trace)
    frames = frames[:: max(1, a.every)]
    label = a.label or "Replay of a recorded run on %s" % frames[0].get("os", "?")
    html = open(os.path.join(ROOT, "demo", "drive_ui.html")).read()
    blob = json.dumps(frames, separators=(",", ":")).replace("</", "<\\/")
    inject = "<script>window.AIP_TRACE=%s;window.AIP_TRACE_LABEL=%s;</script>\n" % (blob, json.dumps(label))
    marker = '<script>\n"use strict";'
    if marker not in html:
        raise SystemExit("drive_ui.html changed: cannot find the script marker")
    open(a.out, "w").write(html.replace(marker, inject + marker, 1))
    print("wrote %s: %d frames, %d bytes" % (a.out, len(frames), os.path.getsize(a.out)))


if __name__ == "__main__":
    main()
