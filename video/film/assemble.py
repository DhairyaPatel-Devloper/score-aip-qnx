#!/usr/bin/env python3
"""Join the scene clips with a different hand-made transition at every scene change (transitions.py),
burn the captions and add the mix: renders/final/*.mp4 + audio/mix.wav + burn.ass -> out/twinlane-film.mp4."""
import json, os, subprocess, sys
import numpy as np
import transitions as T
HERE = os.path.dirname(os.path.abspath(__file__)); F = os.path.join(HERE, "renders", "final")
W, H, FPS = 1920, 1080, 30
plan = json.load(open(os.path.join(F, "plan.json")))
trk = json.load(open(os.path.join(HERE, "b3d", "frames", "h3", "track.json")))["0"]
hx, hy = trk["nose_c"][0] * W, trk["nose_c"][1] * H
hx, hy = 1130 + (hx - 1130) * 1.05, 600 + (hy - 600) * 1.05           # the hook's frozen frame has pushed in by then
CLIPS = ["hook", "title", "stakes", "problem_a", "problem_b", "how", "proof", "drive", "race", "dial", "stats", "close3d", "endcard2"]
JOINS = [  # (function, seconds, extra arguments): one per boundary, in film order
    (T.headlight_bloom, 0.9, dict(cx=hx, cy=hy)),      # the moment -> Twinlane: into the headlights, out of focus, into the title's bokeh
    (T.whip, 0.6, dict(direction=-1)),                 # Twinlane -> why it matters
    (T.zoom_through, 0.7, {}),                         # why it matters -> the problem
    (T.dissolve, 0.3, {}),                             # the same chalkboard: an invisible join
    (T.lane_split, 0.8, {}),                           # the problem -> how it works: the frame parts into two lanes
    (T.cards, 0.7, {}),                                # how it works -> proof
    (T.rack_focus, 0.6, {}),                           # proof -> the drive
    (T.glass_sweep, 0.7, {}),                          # the drive -> why QNX
    (T.iris, 0.7, dict(cx=960, cy=440)),               # why QNX -> the kernel dial opens from its light
    (T.breath, 0.6, {}),                               # the dial -> the numbers
    (T.beam_sweep, 0.8, {}),                           # the numbers -> a passing car's beam leaves us back on the street
    (T.defocus_under, 0.8, {}),                        # the street falls out of focus under the end card
]
assert len(JOINS) == len(CLIPS) - 1
def count(p):
    r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-count_frames", "-show_entries", "stream=nb_read_frames", "-of", "csv=p=0", p], capture_output=True, text=True)
    return int(r.stdout.strip())
def frames(p):
    pr = subprocess.Popen(["ffmpeg", "-v", "error", "-i", p, "-f", "rawvideo", "-pix_fmt", "bgr24", "-"], stdout=subprocess.PIPE, bufsize=W * H * 3 * 4)
    while True:
        b = pr.stdout.read(W * H * 3)
        if len(b) < W * H * 3: break
        yield np.frombuffer(b, np.uint8).reshape(H, W, 3)
    pr.wait()
STAND = dict(a.split("=") for a in sys.argv[1:] if "=" in a)          # a dry run: hook=moment close3d=close_street
paths = [os.path.join(F, STAND.get(c, c) + ".mp4") for c in CLIPS]; N = [count(p) for p in paths]; TF = [int(round(s * FPS)) for _, s, _ in JOINS]
total = sum(N) - sum(TF); dur = total / FPS
print("clips", dict(zip(CLIPS, N)), "total", total, "frames =", round(dur, 3), "s", flush=True)
ass = os.path.join(HERE, "burn.ass").replace(":", r"\:"); fonts = os.path.join(HERE, "brand", "ttf")
os.makedirs(os.path.join(HERE, "out"), exist_ok=True); out = os.path.join(HERE, "out", "dryrun.mp4" if STAND else "twinlane-film.mp4")
enc = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "rawvideo", "-pix_fmt", "bgr24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-",
                        "-i", os.path.join(HERE, "audio", "mix.wav"), "-map", "0:v", "-map", "1:a",
                        "-vf", f"ass={ass}:fontsdir={fonts},fade=t=out:st={dur - 0.8:.3f}:d=0.8,format=yuv420p",
                        "-c:v", "libx264", "-preset", "veryfast", "-crf", "17", "-r", str(FPS),
                        "-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-af", f"atrim=0:{dur:.3f},afade=t=out:st={dur - 1.0:.3f}:d=1.0",
                        "-movflags", "+faststart", "-t", f"{dur:.3f}", out], stdin=subprocess.PIPE)
tail = None; written = 0
for i, p in enumerate(paths):
    it = frames(p); pre = TF[i - 1] if i > 0 else 0; post = TF[i] if i < len(TF) else 0
    if i > 0:
        fn, _, kw = JOINS[i - 1]
        for k in range(pre):
            B = next(it); enc.stdin.write(fn(tail[k], B, (k + 0.5) / pre, **kw).tobytes()); written += 1
    for _ in range(N[i] - pre - post):
        enc.stdin.write(next(it).tobytes()); written += 1
    tail = [next(it).copy() for _ in range(post)]
    for _ in it: pass
    print("joined", CLIPS[i], written, flush=True)
enc.stdin.close(); enc.wait()
print("wrote", out, written, "frames")
