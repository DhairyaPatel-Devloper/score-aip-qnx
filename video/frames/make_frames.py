#!/usr/bin/env python3
"""Draw the storyboard's diagram frames: 1920x1080 PNGs in Twinlane's look.

The scenes that explain the idea have no footage of their own: what
Twinlane is (scene 2), the problem (scene 3) and the end card (scene 15).
These frames give them pictures drawn like the gallery, with the same type,
colours and illustrations, so the diagrams and the QNX footage look like one
film (docs/BRAND.md).

  python3 video/frames/make_frames.py [--results results/qnx-<date>]

It runs tools/make_gallery.py --frames, so it needs what the gallery needs:
Playwright (Chromium) and the fonts Barlow, Barlow Condensed and JetBrains
Mono. Without --results it uses the newest results/qnx-* folder.

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import glob
import os
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))


def newest_qnx_run():
    runs = [d for d in glob.glob(os.path.join(ROOT, "results", "qnx-*"))
            if os.path.exists(os.path.join(d, "results.txt")) and "-test-" not in d]
    return max(runs, key=os.path.getmtime) if runs else None


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--results", help="the QNX results folder (default: the newest results/qnx-*)")
    a = ap.parse_args()
    results = a.results or newest_qnx_run()
    if not results:
        sys.exit("make_frames: no results/qnx-* folder; run ./twinlane test first or pass --results")
    sys.exit(subprocess.call([sys.executable, os.path.join(ROOT, "tools", "make_gallery.py"),
                              "--results", results, "--frames", HERE]))


if __name__ == "__main__":
    main()
