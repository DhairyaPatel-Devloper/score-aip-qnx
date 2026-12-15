#!/usr/bin/env python3
"""Film one scene: open its index.html in Chromium, seek every frame (the template's hf-seek event, or
window.__render), take a JPEG and pipe it to ffmpeg. Frames are pure functions of time, so a scene
renders the same every time and can be redone on its own.

  python3 render.py scenes/<id> [--fps 30] [--seconds S] [--from T] [--scale K] [--out file.mp4]

--from shifts the scene's time (start inside the template), --scale plays template time at K x scene time.
--map 'a:b,c:d,...' maps scene time to template time piecewise-linearly instead (seconds)."""
import argparse, functools, http.server, json, os, subprocess, sys, threading, time
from playwright.sync_api import sync_playwright

ap = argparse.ArgumentParser()
ap.add_argument("scene")
ap.add_argument("--fps", type=float, default=30)
ap.add_argument("--seconds", type=float)
ap.add_argument("--from", dest="t0", type=float, default=0.0)
ap.add_argument("--scale", type=float, default=1.0)
ap.add_argument("--map", default="")
ap.add_argument("--out")
ap.add_argument("--still", type=float, action="append", help="write a PNG of this scene time and stop")
ap.add_argument("--size", default="1920x1080", help="page size, WxH (a thumbnail is 1800x1200)")
a = ap.parse_args()
scene = os.path.abspath(a.scene)
sid = os.path.basename(scene.rstrip("/"))
cues = open(os.path.join(scene, "cues.js")).read() if os.path.exists(os.path.join(scene, "cues.js")) else ""
seconds = a.seconds
if seconds is None and "window.SCENE" in cues:
    seconds = json.loads(cues.split("window.SCENE = ", 1)[1].split(";\n", 1)[0])["seconds"]
pairs = [tuple(map(float, p.split(":"))) for p in a.map.split(",") if p]


def tmap(t):
    if pairs:
        if t <= pairs[0][0]:
            return pairs[0][1] + (t - pairs[0][0])
        for (s0, u0), (s1, u1) in zip(pairs, pairs[1:]):
            if t <= s1:
                return u0 + (u1 - u0) * (t - s0) / (s1 - s0)
        return pairs[-1][1] + (t - pairs[-1][0])
    return a.t0 + t * a.scale


class Q(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *x): pass

root = os.path.dirname(os.path.dirname(scene))  # film/ so ../../brand works from scenes/<id>/
srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Q, directory=root))
threading.Thread(target=srv.serve_forever, daemon=True).start()
url = f"http://127.0.0.1:{srv.server_address[1]}/scenes/{sid}/index.html"
out = a.out or os.path.join(os.path.dirname(os.path.dirname(scene)), "renders", f"{sid}.mp4")
os.makedirs(os.path.dirname(out), exist_ok=True)

with sync_playwright() as p:
    b = p.chromium.launch(executable_path="/usr/bin/google-chrome", args=["--force-color-profile=srgb", "--hide-scrollbars"])
    W_, H_ = (int(v) for v in a.size.split("x"))
    pg = b.new_page(viewport={"width": W_, "height": H_}, device_scale_factor=1)
    errs = []
    pg.on("pageerror", lambda e: errs.append(str(e)))
    pg.on("console", lambda m: errs.append(m.text) if m.type == "error" else None)
    pg.goto(url, wait_until="load")
    pg.evaluate("document.fonts.ready")
    pg.wait_for_timeout(400)
    seek = """t => { if (window.__render) return window.__render(t); else window.dispatchEvent(new CustomEvent('hf-seek', {detail: {time: t}})); }"""
    if a.still:
        for st in a.still:
            pg.evaluate(seek, tmap(st))
            pg.wait_for_timeout(60)
            pth = os.path.join(os.path.dirname(out), f"{sid}-{st:06.2f}.png")
            pg.screenshot(path=pth)
            print("still", pth)
        if errs:
            print("page errors:", errs[:5])
        b.close(); srv.shutdown(); sys.exit(0)
    n = int(round(seconds * a.fps))
    ff = subprocess.Popen(["ffmpeg", "-v", "error", "-y", "-f", "image2pipe", "-framerate", str(a.fps), "-c:v", "mjpeg",
                           "-i", "-", "-c:v", "libx264", "-preset", "veryfast", "-crf", "16", "-pix_fmt", "yuv420p",
                           "-r", str(a.fps), out], stdin=subprocess.PIPE)
    t_start = time.time()
    for i in range(n):
        pg.evaluate(seek, tmap(i / a.fps))
        ff.stdin.write(pg.screenshot(type="jpeg", quality=93))
        if i % 150 == 0:
            el = time.time() - t_start
            print(f"{sid}: frame {i}/{n} ({el:.0f} s)", flush=True)
    ff.stdin.close(); ff.wait()
    b.close()
srv.shutdown()
if errs:
    print("page errors:", errs[:5])
print(f"{sid}: {n} frames, {seconds:.2f} s -> {out} in {time.time() - t_start:.0f} s")
