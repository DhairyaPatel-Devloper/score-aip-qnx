#!/usr/bin/env python3
"""Short looping GIFs for the Devpost story, cut from the film's own scene clips (renders/final, no captions).
Each fades in and out so the loop restarts cleanly. Writes docs/gifs/<name>.gif in the repo.
  python3 make_gifs.py [repo/docs/gifs] [name ...]"""
import os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); SRC = os.path.join(HERE, "renders", "final")
OUT = sys.argv[1] if len(sys.argv) > 1 and "/" in sys.argv[1] else os.path.join(HERE, "..", "..", "docs", "gifs")
ONLY = [a for a in sys.argv[1:] if "/" not in a]
# name: (clip, start s, end s, fps, width[, crop w:h:x:y in 1920x1080 frame pixels])
GIFS = {
    "01-the-moment":      ("hook",      1.70,  9.60, 10, 720),   # 61 km/h, a person 31 m ahead, time freezes: 1.8 s
    "02-the-problem":     ("problem_b", 0.80,  4.90, 12, 720),   # one CPU shared fairly: the brake waits behind the chatter, LATE
    "03-two-lanes":       ("title",     2.00,  9.40, 12, 720),   # Twinlane: brake AI and co-pilot, each in its own lane, one QNX computer
    "04-how-it-works":    ("how",       1.20,  9.90, 12, 720),   # no queue for the brake, a fixed CPU budget for the co-pilot
    "05-the-drive":       ("title",    11.20, 20.40, 12, 720),   # 2,098 brake answers, 0 late, then the crash and the 49 ms restart
    "06-crash":           ("drive",    11.80, 19.90, 10, 800),   # the real dashboard, replaying the QNX drive: the AI service killed, back in 49 ms
    "07-on-qnx":          ("proof",     1.00,  9.80, 10, 720),   # real output of the QNX run: QNX OS 8.0, qcc, one command, 26 of 26
    "08-priority":        ("race",      3.40, 12.20, 12, 720),   # same code: the brake served at 0 on Linux, at 30 on QNX
    "09-budget":          ("race",     15.40, 23.60, 12, 720),   # beside a CPU hog: the co-pilot 8% on Linux, 20% on QNX
    "10-kernel-trace":    ("stats",     2.30,  6.20, 12, 720),   # QNX kernel trace: 0 of 100 brake requests preempted
    "11-stopped-in-time": ("close3d",   0.40,  6.10, 10, 720),   # back on that street: the car stops 10.5 m short
}
os.makedirs(OUT, exist_ok=True)
for name, (clip, a, b, fps, w, *crop) in GIFS.items():
    if ONLY and name not in ONLY: continue
    d = b - a; out = os.path.join(OUT, name + ".gif")
    pre = ((f"crop={crop[0]}," if crop else "") + f"fps={fps},scale={w}:-2:flags=lanczos,"
           f"hqdn3d=3:2:6:4,"
           f"fade=t=in:st=0:d=0.25:color=0x05080B,fade=t=out:st={d - 0.35:.2f}:d=0.35:color=0x05080B")
    vf = f"{pre},split[a][b];[a]palettegen=max_colors=128:stats_mode=diff[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle"
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-ss", f"{a:.2f}", "-t", f"{d:.2f}", "-i", os.path.join(SRC, clip + ".mp4"),
                    "-filter_complex", vf, "-loop", "0", out], check=True)
    print(f"{name}.gif  {d:.1f} s  {os.path.getsize(out) / 1e6:.2f} MB", flush=True)
