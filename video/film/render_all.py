#!/usr/bin/env python3
"""Render every scene of the film at 30 fps with transition handles, into renders/final/.
Each scene clip covers its timeline span plus half of each neighbouring transition, so the xfade join
keeps every picture on the narration's clock. Skips clips that already exist (resumable)."""
import json, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
T = {s["id"]: s for s in json.load(open(os.path.join(HERE, "timeline.json")))["scenes"]}
ORDER = ["hook", "title", "stakes", "problem", "how", "proof", "drive", "race", "dial", "stats", "close"]
D = [0.9, 0.6, 0.7, 0.8, 0.7, 0.6, 0.7, 0.7, 0.6, 0.8]          # transition after each scene (assemble2.py)
CARD = 4.95; CARD_T = 0.8          # the end card starts this far into the close, under this long a transition
OUT = os.path.join(HERE, "renders", "final")
SPLIT = 11.48                     # where the chalk graph hands over to the queue and Mars (problem scene time)
os.makedirs(OUT, exist_ok=True)
jobs = []
for i, sid in enumerate(ORDER):
    S = T["moment" if sid == "hook" else sid]["seconds"]
    a = D[i - 1] / 2 if i > 0 else 0.0
    b = D[i] / 2 if i < len(D) else 0.0
    if sid == "problem":
        jobs.append(("problem", "problem_a", -a, SPLIT + a + 0.15))
        jobs.append(("problem_b", "problem_b", -0.15, (S - SPLIT) + 0.15 + b))
    elif sid == "close":
        jobs.append(("close3d", "close3d", -a, CARD + CARD_T + a))
        jobs.append(("endcard2", "endcard2", 0.0, S - CARD))
    elif sid == "title":
        jobs.append(("title4", "title", -a, S + a + b))      # our title: the mark, the two lanes, then the drive drawn from its data
    else:
        jobs.append((sid, sid, -a, S + a + b))
json.dump({"order": ORDER, "d": D, "jobs": jobs}, open(os.path.join(OUT, "plan.json"), "w"), indent=1)
only = sys.argv[1:]
for scene, name, t0, secs in jobs:
    if only and name not in only:
        continue
    out = os.path.join(OUT, name + ".mp4")
    if os.path.exists(out) and not only:
        print("have", name, flush=True); continue
    cmd = ["nice", "-n", "5", "python3", os.path.join(HERE, "render.py"), os.path.join(HERE, "scenes", scene),
           "--from", f"{t0:.4f}", "--seconds", f"{secs:.4f}", "--out", out]
    print("render", name, f"from {t0:.2f} for {secs:.2f} s", flush=True)
    r = subprocess.run(cmd, capture_output=True, text=True)
    print(r.stdout.strip().splitlines()[-1] if r.stdout.strip() else "", r.stderr[-400:] if r.returncode else "", flush=True)
    if r.returncode:
        print("FAILED", name, flush=True)
print("ALL RENDERED", flush=True)
