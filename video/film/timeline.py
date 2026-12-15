#!/usr/bin/env python3
"""The words set the clock: scene and line times from the voiced clips (voice/lines.json).
Writes timeline.json and, for every scene, scenes/<id>/cues.js with that scene's line times."""
import json, os
HERE = os.path.dirname(os.path.abspath(__file__))
S = json.load(open(os.path.join(HERE, "script.json")))
L = json.load(open(os.path.join(HERE, "voice", "lines.json")))
LEAD, GAP, TAIL, END_HOLD = 0.3, 0.25, 0.35, 2.6
t, scenes = 0.0, []
for i, sc in enumerate(S["scenes"]):
    start = t
    cur = start + (0.5 if i == 0 else LEAD)
    lines = []
    for j, ln in enumerate(sc["lines"]):
        d = L[ln["id"]]["seconds"]
        lines.append({"id": ln["id"], "voice": ln["voice"], "text": ln["text"], "start": round(cur, 3), "end": round(cur + d, 3)})
        cur += d + (GAP if j < len(sc["lines"]) - 1 else 0)
    end = cur + (END_HOLD if i == len(S["scenes"]) - 1 else TAIL)
    end = max(end, start + sc.get("min", 0))
    scenes.append({"id": sc["id"], "template": sc["template"], "start": round(start, 3), "end": round(end, 3),
                   "seconds": round(end - start, 3), "lines": lines})
    t = end
json.dump({"seconds": round(t, 3), "scenes": scenes}, open(os.path.join(HERE, "timeline.json"), "w"), indent=1)
for sc in scenes:
    d = os.path.join(HERE, "scenes", sc["id"])
    os.makedirs(d, exist_ok=True)
    local = {ln["id"]: [round(ln["start"] - sc["start"], 3), round(ln["end"] - sc["start"], 3)] for ln in sc["lines"]}
    open(os.path.join(d, "cues.js"), "w").write(
        f"window.SCENE = {json.dumps({'id': sc['id'], 'seconds': sc['seconds']})};\nwindow.CUES = {json.dumps(local)};\n")
m, s = divmod(t, 60)
print(f"film: {int(m)}:{s:04.1f} ({t:.1f} s)")
for sc in scenes:
    print(f"  {sc['start']:6.1f}-{sc['end']:6.1f}  {sc['seconds']:5.1f} s  {sc['id']:8} {sc['template']}")
