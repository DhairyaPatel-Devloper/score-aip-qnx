#!/usr/bin/env python3
"""Join the scene clips with xfade transitions, burn the captions, and mux the mix:
renders/final/*.mp4 + audio/mix.wav + burn.ass -> out/twinlane-film.mp4 (1920x1080, 30 fps, AAC 48 kHz)."""
import json, os, subprocess
HERE = os.path.dirname(os.path.abspath(__file__))
F = os.path.join(HERE, "renders", "final")
plan = json.load(open(os.path.join(F, "plan.json")))
D = plan["d"]
KIND = ["fade", "fadeblack", "smoothleft", "fadeblack", "fade", "smoothup", "fadeblack", "smoothleft", "fade", "fadeblack"]
def dur(p):
    r = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-count_frames", "-show_entries", "stream=nb_read_frames", "-of", "csv=p=0", p], capture_output=True, text=True)
    return int(r.stdout.strip()) / 30.0
names = ["moment", "mind", "stakes", "problem_a", "problem_b", "reveal", "proof", "drive", "race", "dial", "stats", "close_street", "endcard"]
L = {n: dur(os.path.join(F, n + ".mp4")) for n in names}
inputs = []
for n in names: inputs += ["-i", os.path.join(F, n + ".mp4")]
idx = {n: i for i, n in enumerate(names)}
fc = []
for n in names: fc.append(f"[{idx[n]}:v]settb=AVTB,fps=30,format=yuv420p[{n}]")
# inner joins: the two halves of the problem (same chalkboard) and the close (street, then the end card)
fc.append(f"[problem_a][problem_b]xfade=transition=fade:duration=0.3:offset={L['problem_a'] - 0.3:.4f}[problem]")
fc.append(f"[close_street][endcard]xfade=transition=fade:duration=0.45:offset={L['close_street'] - 0.45:.4f}[close]")
seq = ["moment", "mind", "stakes", "problem", "reveal", "proof", "drive", "race", "dial", "stats", "close"]
LL = dict(L); LL["problem"] = L["problem_a"] + L["problem_b"] - 0.3; LL["close"] = L["close_street"] + L["endcard"] - 0.45
cur, curlen = seq[0], LL[seq[0]]
for i, n in enumerate(seq[1:]):
    off = curlen - D[i]
    out = f"j{i}"
    fc.append(f"[{cur}][{n}]xfade=transition={KIND[i]}:duration={D[i]}:offset={off:.4f}[{out}]")
    cur, curlen = out, curlen + LL[n] - D[i]
total = curlen
ass = os.path.join(HERE, "burn.ass").replace(":", r"\:")
fonts = os.path.join(HERE, "brand", "ttf")
fc.append(f"[{cur}]ass={ass}:fontsdir={fonts},fade=t=out:st={total - 0.8:.3f}:d=0.8[v]")
os.makedirs(os.path.join(HERE, "out"), exist_ok=True)
out = os.path.join(HERE, "out", "twinlane-film.mp4")
cmd = ["ffmpeg", "-v", "error", "-stats", "-y"] + inputs + ["-i", os.path.join(HERE, "audio", "mix.wav"),
       "-filter_complex", ";".join(fc), "-map", "[v]", "-map", f"{len(names)}:a",
       "-c:v", "libx264", "-preset", "veryfast", "-crf", "18", "-pix_fmt", "yuv420p", "-r", "30",
       "-c:a", "aac", "-b:a", "192k", "-ar", "48000", "-af", f"atrim=0:{total:.3f},afade=t=out:st={total - 1.0:.3f}:d=1.0",
       "-movflags", "+faststart", "-t", f"{total:.3f}", out]
print("total", round(total, 3), "s; clips", {k: round(v, 2) for k, v in LL.items() if k in seq})
subprocess.run(cmd, check=True)
print("wrote", out)
