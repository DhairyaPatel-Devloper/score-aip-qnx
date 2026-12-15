#!/usr/bin/env python3
"""Bake the QNX drive trace into the real dashboard (tools/make_replay.py) and let the film seek it frame
by frame: adds window.__seek(t), which calls the dashboard's own seek. Writes scenes/drive/dash.html."""
import os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", "..", "..", ".."))
out = os.path.join(HERE, "dash.html")
subprocess.run([sys.executable, os.path.join(ROOT, "tools", "make_replay.py"),
                os.path.join(ROOT, "results", "qnx-20261214-2025", "drive_trace.jsonl"), out,
                "--label", "Drive recorded on QNX OS 8.0, replayed"], check=True)
s = open(out).read()
hook = '<script>window.__seek = (t) => { if (typeof seekTo === "function" && seekTo) seekTo(t) };</script>\n'
i = s.rindex("</body>")
open(out, "w").write(s[:i] + hook + s[i:])
print("wrote", out)
