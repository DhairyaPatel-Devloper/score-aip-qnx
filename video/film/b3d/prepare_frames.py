#!/usr/bin/env python3
"""Bring the 3D frames into the film: upscale the 720p shots to 1920x1080 (Lanczos, a light sharpen) and
write each shot's screen-position track as a script the scenes can load."""
import cv2, glob, json, os, sys
HERE = os.path.dirname(os.path.abspath(__file__)); DST = os.path.join(HERE, "..", "scenes", "hook", "frames")
for shot in ("h3", "lead", "c1", "h1"):
    src = os.path.join(HERE, "frames", shot); fs = sorted(glob.glob(os.path.join(src, "[0-9]*.jpg")))
    if not fs: continue
    os.makedirs(os.path.join(DST, shot), exist_ok=True)
    for f in fs:
        out = os.path.join(DST, shot, os.path.basename(f))
        if os.path.exists(out) and os.path.getmtime(out) > os.path.getmtime(f): continue
        im = cv2.imread(f)
        if im.shape[1] != 1920:
            im = cv2.resize(im, (1920, 1080), interpolation=cv2.INTER_LANCZOS4)
            im = cv2.addWeighted(im, 1.35, cv2.GaussianBlur(im, (0, 0), 1.6), -0.35, 0)
        cv2.imwrite(out, im, [cv2.IMWRITE_JPEG_QUALITY, 93])
    tr = json.load(open(os.path.join(src, "track.json")))
    open(os.path.join(DST, f"track_{shot}.js"), "w").write(f"window.TRACK = window.TRACK || {{}}; window.TRACK[{json.dumps(shot)}] = {json.dumps(tr)};\n")
    print(shot, len(fs), "frames")
