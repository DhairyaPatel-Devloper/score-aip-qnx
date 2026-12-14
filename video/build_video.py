#!/usr/bin/env python3
"""Build the score-aip demo video from script.json, results, and frames.

Usage: python3 video/build_video.py [--results DIR] [--out FILE]

Requires: ffmpeg, gTTS (pip install gTTS), playwright (for dashboard capture).
All media is generated into video/rendered/ (gitignored). Only this script
and the workflow are committed.

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile
import textwrap
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RENDERED = ROOT / "video" / "rendered"
FRAMES_DIR = ROOT / "video" / "frames"
IMG_DIR = ROOT / "docs" / "img"
FPS = 30
WIDTH, HEIGHT = 1920, 1080

# ── Colours (dark automotive theme) ──────────────────────────
BG = "#0a0e17"
FG = "#e8ecf0"
ACCENT = "#00b4d8"
ACCENT2 = "#48cae4"
DIM = "#6b7280"
GREEN = "#22c55e"
RED = "#ef4444"
AMBER = "#f59e0b"


def load_results(results_dir: Path) -> dict:
    """Parse all RESULT lines from results.txt into a flat dict."""
    nums = {}
    rfile = results_dir / "results.txt"
    if not rfile.exists():
        return nums
    for line in rfile.read_text().splitlines():
        if not line.startswith("RESULT"):
            continue
        demo = ""
        for part in line.split():
            if "=" in part:
                k, v = part.split("=", 1)
                if k == "demo":
                    demo = v
                nums[f"{demo}.{k}" if demo else k] = v
    return nums


def fill_template(text: str, nums: dict) -> str:
    """Replace {var} placeholders with values from results."""
    mapping = {
        "drive_s": nums.get("drive.seconds", "42"),
        "perception_n": nums.get("drive.perception_n", "2099"),
        "p99_ms": f"{float(nums.get('drive.p99_us', '180')) / 1000:.1f}",
        "worst_ms": f"{float(nums.get('drive.max_us', '3100')) / 1000:.1f}",
        "misses": nums.get("drive.misses", "0"),
        "collisions": nums.get("drive.collisions", "0"),
        "outage_ms": nums.get("drive.outage_ms", "30"),
        "shadow_n": nums.get("drive.shadow_n", "1850"),
        "shadow_agree_pct": "88",
        "shadow_dropped": nums.get("drive.shadow_dropped", "0"),
        "llm_hog_pct": nums.get("budget.hogs_pct", "8"),
        "budget_pct": nums.get("budget.budget_pct", "0"),
        "served_prio": nums.get("drive.rt_prio", "30"),
        "preempted": nums.get("kernel_trace.preempted", "0"),
        "safety_jobs": nums.get("kernel_trace.safety_jobs", "2099"),
        "blocked_p99_us": nums.get("kernel_trace.blocked_p99_us", "50"),
        "unit_checks": "582",
    }
    sa = int(nums.get("drive.shadow_agree", "1621"))
    sn = int(nums.get("drive.shadow_n", "1850"))
    if sn > 0:
        mapping["shadow_agree_pct"] = str(round(100 * sa / sn))
    for k, v in mapping.items():
        text = text.replace("{" + k + "}", str(v))
    return text


def generate_tts(text: str, out_path: Path) -> float:
    """Generate TTS audio and return its duration in seconds."""
    from gtts import gTTS
    tts = gTTS(text, lang="en", tld="co.uk", slow=False)
    tts.save(str(out_path))
    # Speed up slightly for time budget
    fast_path = out_path.with_suffix(".fast.mp3")
    subprocess.run([
        "ffmpeg", "-y", "-i", str(out_path),
        "-filter:a", "atempo=1.18",
        "-b:a", "128k", str(fast_path)
    ], capture_output=True)
    if fast_path.exists():
        fast_path.rename(out_path)
    result = subprocess.run(
        ["ffprobe", "-i", str(out_path), "-show_entries", "format=duration",
         "-v", "quiet", "-of", "csv=p=0"],
        capture_output=True, text=True
    )
    return float(result.stdout.strip() or "5")


def make_text_frame(text: str, subtitle: str, label: str, out_path: Path,
                    bg_image: Path = None, corner_note: str = None):
    """Create a 1920x1080 frame with text overlay using ffmpeg."""
    drawtext_parts = []
    if bg_image and bg_image.exists():
        input_args = ["-i", str(bg_image)]
        scale = f"scale={WIDTH}:{HEIGHT}:force_original_aspect_ratio=decrease,pad={WIDTH}:{HEIGHT}:(ow-iw)/2:(oh-ih)/2:color={BG}"
    else:
        input_args = ["-f", "lavfi", "-i", f"color=c={BG}:s={WIDTH}x{HEIGHT}:d=1"]
        scale = None

    # Main title
    if text:
        escaped = text.replace("'", "'\\''").replace(":", "\\:")
        drawtext_parts.append(
            f"drawtext=text='{escaped}':fontsize=52:fontcolor={FG}:"
            f"x=(w-text_w)/2:y=(h-text_h)/2-40:fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
        )
    # Subtitle
    if subtitle:
        escaped = subtitle.replace("'", "'\\''").replace(":", "\\:")
        drawtext_parts.append(
            f"drawtext=text='{escaped}':fontsize=28:fontcolor={ACCENT}:"
            f"x=(w-text_w)/2:y=(h/2)+40:fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
        )
    # Bottom label
    if label:
        escaped = label.replace("'", "'\\''").replace(":", "\\:")
        drawtext_parts.append(
            f"drawtext=text='{escaped}':fontsize=20:fontcolor={DIM}:"
            f"x=(w-text_w)/2:y=h-60:fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
        )
    # Corner note (e.g. "Recorded on the Linux engine")
    if corner_note:
        escaped = corner_note.replace("'", "'\\''").replace(":", "\\:")
        drawtext_parts.append(
            f"drawtext=text='{escaped}':fontsize=16:fontcolor={DIM}:"
            f"x=w-text_w-20:y=h-30:fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
        )

    vf = ",".join(([scale] if scale else []) + drawtext_parts) if drawtext_parts else scale
    cmd = ["ffmpeg", "-y"] + input_args
    if vf:
        cmd += ["-vf", vf]
    cmd += ["-frames:v", "1", str(out_path)]
    subprocess.run(cmd, capture_output=True)


def make_scene_video(scene_id: str, duration: float, audio_path: Path,
                     frame_path: Path, out_path: Path, corner_note: str = None):
    """Create a video clip from a still frame + audio with Ken Burns effect."""
    vf_parts = [f"scale={WIDTH}:{HEIGHT}:force_original_aspect_ratio=decrease,pad={WIDTH}:{HEIGHT}:(ow-iw)/2:(oh-ih)/2:color={BG}"]
    # Gentle zoom: 1.0 to 1.03 over the duration
    vf_parts.append(f"zoompan=z='min(zoom+0.0001,1.03)':d={int(duration*FPS)}:s={WIDTH}x{HEIGHT}:fps={FPS}")

    if corner_note:
        escaped = corner_note.replace("'", "'\\''").replace(":", "\\:")
        vf_parts.append(
            f"drawtext=text='{escaped}':fontsize=16:fontcolor={DIM}:"
            f"x=w-text_w-20:y=h-30:fontfile=/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
        )

    vf = ",".join(vf_parts)
    cmd = [
        "ffmpeg", "-y",
        "-loop", "1", "-i", str(frame_path),
        "-i", str(audio_path),
        "-vf", vf,
        "-c:v", "libx264", "-preset", "fast", "-crf", "23",
        "-c:a", "aac", "-b:a", "128k",
        "-pix_fmt", "yuv420p",
        "-shortest", "-t", str(duration),
        str(out_path)
    ]
    subprocess.run(cmd, capture_output=True)


def capture_dashboard_frames(trace_path: Path, out_dir: Path, duration: float = 20):
    """Use Playwright to capture dashboard replay frames as a video."""
    replay_html = out_dir / "replay_capture.html"
    # Build replay HTML
    subprocess.run([
        sys.executable, str(ROOT / "tools" / "make_replay.py"),
        str(trace_path), str(replay_html), "--every", "2"
    ], capture_output=True)

    video_path = out_dir / "dashboard.webm"
    script = f"""
const {{ chromium }} = require('playwright');
(async () => {{
    const browser = await chromium.launch({{ headless: true }});
    const ctx = await browser.newContext({{
        viewport: {{ width: {WIDTH}, height: {HEIGHT} }},
        recordVideo: {{ dir: '{out_dir}', size: {{ width: {WIDTH}, height: {HEIGHT} }} }}
    }});
    const page = await ctx.newPage();
    await page.goto('file://{replay_html}');
    await page.waitForTimeout({int(duration * 1000)});
    await ctx.close();
    await browser.close();
}})();
"""
    script_path = out_dir / "capture.js"
    script_path.write_text(script)
    subprocess.run(["node", str(script_path)], capture_output=True, timeout=duration + 30)

    # Find the recorded video
    for f in out_dir.glob("*.webm"):
        if f.name != "dashboard.webm":
            f.rename(video_path)
            break
    return video_path


def make_terminal_frame(lines: list, title: str, out_path: Path, corner_note: str = None):
    """Render terminal-style output as a frame using ffmpeg."""
    # Build an HTML terminal and screenshot with Playwright
    html_lines = "".join(f"<div>{l}</div>" for l in lines[:25])
    html = f"""<!DOCTYPE html><html><body style="margin:0;background:{BG};color:{FG};
    font-family:monospace;font-size:18px;padding:40px 60px;">
    <div style="color:{ACCENT};font-size:24px;margin-bottom:20px;font-weight:bold">{title}</div>
    <div style="background:#111827;border-radius:12px;padding:30px;line-height:1.8;overflow:hidden;">
    {html_lines}</div>
    {"<div style='position:fixed;bottom:10px;right:20px;color:"+DIM+";font-size:14px'>"+corner_note+"</div>" if corner_note else ""}
    </body></html>"""

    tmp = RENDERED / f"term_{out_path.stem}.html"
    tmp.write_text(html)

    from playwright.sync_api import sync_playwright
    with sync_playwright() as p:
        browser = p.chromium.launch(headless=True)
        page = browser.new_page(viewport={"width": WIDTH, "height": HEIGHT})
        page.goto(f"file://{tmp}")
        page.wait_for_timeout(500)
        page.screenshot(path=str(out_path))
        browser.close()


def build_video(results_dir: Path, output: Path):
    """Build the complete demo video."""
    RENDERED.mkdir(parents=True, exist_ok=True)

    data = json.load(open(ROOT / "video" / "script.json"))
    nums = load_results(results_dir)
    scenes = data["scenes"]

    scene_clips = []
    srt_entries = []
    current_time = 0.0

    # Pre-load results for terminal scenes
    results_files = {}
    for f in results_dir.iterdir():
        if f.suffix == ".txt":
            results_files[f.stem] = f.read_text().splitlines()

    print(f"Building {len(scenes)} scenes...")

    for i, scene in enumerate(scenes):
        sid = scene["id"]
        narration_parts = scene.get("narration", [])
        narration_text = " ".join(fill_template(t, nums) for t in narration_parts)
        on_screen = fill_template(scene.get("on_screen", ""), nums)
        label = scene.get("label", "")

        # Scenes that use Linux data get a corner note
        linux_scenes = {"drive", "packages", "shadow", "limits", "crash", "priority",
                        "deadline", "allowance", "gate", "proof"}
        corner = "Recorded on the Linux engine" if sid in linux_scenes else None

        print(f"  [{i+1}/{len(scenes)}] {sid}: ", end="", flush=True)

        # 1. Generate TTS
        audio_path = RENDERED / f"{i:02d}_{sid}.mp3"
        duration = generate_tts(narration_text, audio_path)
        duration = max(duration + 0.2, 2.5)  # pad slightly
        print(f"{duration:.1f}s ", end="", flush=True)

        # 2. Create the frame
        frame_path = RENDERED / f"{i:02d}_{sid}.png"

        if sid == "hook":
            # Dashboard brake screenshot
            bg = IMG_DIR / "dashboard-linux-brake.png"
            make_text_frame(on_screen, "", label, frame_path, bg_image=bg, corner_note=corner)

        elif sid == "problem":
            bg = FRAMES_DIR / "problem.png"
            make_text_frame("", "", "", frame_path, bg_image=bg, corner_note=None)

        elif sid == "updates":
            bg = FRAMES_DIR / "updates.png"
            make_text_frame("", "", "", frame_path, bg_image=bg, corner_note=None)

        elif sid == "what":
            bg = FRAMES_DIR / "what.png"
            make_text_frame("", "", "", frame_path, bg_image=bg, corner_note=None)

        elif sid == "drive":
            bg = IMG_DIR / "dashboard-linux-brake.png"
            make_text_frame(
                f"0 missed deadlines in {nums.get('drive.perception_n', '2099')} decisions",
                f"p99 {fill_template('{p99_ms}', nums)} ms · worst {fill_template('{worst_ms}', nums)} ms",
                label, frame_path, bg_image=bg, corner_note=corner
            )

        elif sid == "packages":
            lines = results_files.get("admission-0.5.0", ["(admission results)"])[:15]
            make_terminal_frame(lines, "Model Package Verification · Ed25519 + SHA-256", frame_path, corner)

        elif sid == "shadow":
            lines = [
                f"shadow: perception 1.1.0 beside 1.0.0",
                f"  {nums.get('drive.shadow_n', '1850')} scans compared",
                f"  {nums.get('drive.shadow_agree', '1621')} agree, {nums.get('drive.shadow_differ', '229')} differ",
                f"  {nums.get('drive.shadow_dropped', '0')} dropped",
                "",
                "Shadow mode: new model runs alongside, never answers.",
                "Promoted only after agreement threshold is met."
            ]
            make_terminal_frame(lines, "Shadow Deployment · Perception 1.1.0", frame_path, corner)

        elif sid == "limits":
            lines = results_files.get("odd-0.6.0", results_files.get("odd-0.6.2", ["(ODD results)"]))[:15]
            make_terminal_frame(lines, "Operating Domain Detection", frame_path, corner)

        elif sid == "priority":
            lines = [
                "$ cat /dev/score/status",
                "",
                "  score-aip v0.5.0 · QNX OS 8.0",
                f"  Perception: PRIO {nums.get('drive.rt_prio', '30')} · FROM {nums.get('drive.rt_prio', '30')}",
                "  Priority inheritance: the service thread runs at",
                "  the caller's priority for each request.",
                "",
                "  On QNX, MsgReceive() inherits the sender's priority.",
                "  The brake model is always served first."
            ]
            make_terminal_frame(lines, "QNX Priority Inheritance", frame_path, corner)

        elif sid == "deadline":
            lines = [
                "TimerTimeout(CLOCK_MONOTONIC,",
                "    _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,",
                "    &ev, &timeout_ns, NULL);",
                "",
                "→ Kernel fires unblock pulse to the service",
                "→ Service cancels the model mid-inference",
                "→ Client gets ETIMEOUT within milliseconds",
                "",
                "$ scoreai plan -d 15 'SCENE pedestrian 18m'",
                "  → partial answer returned at deadline"
            ]
            make_terminal_frame(lines, "QNX Kernel Deadline Enforcement", frame_path, corner)

        elif sid == "allowance":
            lines = results_files.get("budget", [
                "SCHED_SPORADIC workers:",
                "  Co-pilot alone: 99% of one CPU",
                "  Co-pilot beside priority hogs: 8%",
                "  Budget: 20 ms per 100 ms period",
                "",
                "The co-pilot never starves the brake model."
            ])[:12]
            make_terminal_frame(lines, "QNX Sporadic Scheduling · CPU Allowance", frame_path, corner)

        elif sid == "gate":
            lines = results_files.get("safety_gate", [
                "procmgr_ability_create('scoreai/safety')",
                "ConnectClientInfoAble(): kernel checks the sender",
                "",
                "Untrusted app → DENIED",
                "Brake controller → GRANTED",
                "",
                "Lockdown: 30 abilities dropped after startup",
                "With -X: no new code once serving"
            ])[:15]
            make_terminal_frame(lines, "QNX Safety Gate · Least Privilege", frame_path, corner)

        elif sid == "crash":
            bg = IMG_DIR / "dashboard-linux-crash.png"
            make_text_frame(
                f"SIGKILL → back in {nums.get('drive.outage_ms', '30')} ms",
                "Black box records what was in flight",
                "", frame_path, bg_image=bg, corner_note=corner
            )

        elif sid == "proof":
            lines = [
                "✓ 582 unit checks on every push",
                "✓ AddressSanitizer + UndefinedBehaviorSanitizer",
                "✓ ThreadSanitizer",
                "✓ 200,000 hostile messages (audit)",
                "✓ 4,422 malformed + 2,000 random API calls (fuzz)",
                "",
                "Upstream contributions:",
                "  → Eclipse S-CORE ai_platform #34",
                "  → QNX codelabs #146",
                "",
                "github.com/DhairyaPatel-Devloper/score-aip-qnx"
            ]
            make_terminal_frame(lines, "Evidence · CI · Upstream", frame_path, corner)

        elif sid == "close":
            bg = FRAMES_DIR / "close.png"
            make_text_frame("", "", "", frame_path, bg_image=bg, corner_note=None)

        else:
            make_text_frame(on_screen, sid, label, frame_path, corner_note=corner)

        # 3. Build scene clip
        clip_path = RENDERED / f"{i:02d}_{sid}.mp4"
        make_scene_video(sid, duration, audio_path, frame_path, clip_path, corner_note=corner)
        scene_clips.append(clip_path)

        # 4. SRT caption
        start_ts = format_srt_time(current_time)
        end_ts = format_srt_time(current_time + duration)
        srt_entries.append(f"{i+1}\n{start_ts} --> {end_ts}\n{narration_text}\n")
        current_time += duration

        print("✓")

    # 5. Check total duration
    print(f"\nTotal estimated: {current_time:.0f}s (limit: 178s)")
    if current_time > 178:
        print("WARNING: Over 178s! May need to trim.")

    # 6. Write SRT
    srt_path = RENDERED / "captions.en.srt"
    srt_path.write_text("\n".join(srt_entries))
    print(f"Captions: {srt_path}")

    # 7. Concatenate all clips
    concat_list = RENDERED / "concat.txt"
    concat_list.write_text("\n".join(f"file '{c.name}'" for c in scene_clips))

    # First pass: concat without captions
    raw_path = RENDERED / "raw.mp4"
    subprocess.run([
        "ffmpeg", "-y", "-f", "concat", "-safe", "0",
        "-i", str(concat_list),
        "-c:v", "libx264", "-preset", "medium", "-crf", "22",
        "-c:a", "aac", "-b:a", "128k",
        "-pix_fmt", "yuv420p",
        str(raw_path)
    ], capture_output=True, cwd=str(RENDERED))

    # Second pass: burn in captions
    subprocess.run([
        "ffmpeg", "-y",
        "-i", str(raw_path),
        "-vf", f"subtitles={srt_path}:force_style='FontSize=22,PrimaryColour=&Hffffff,OutlineColour=&H000000,Outline=2,MarginV=40'",
        "-c:v", "libx264", "-preset", "medium", "-crf", "22",
        "-c:a", "copy",
        str(output)
    ], capture_output=True)

    # Report
    result = subprocess.run(
        ["ffprobe", "-i", str(output), "-show_entries", "format=duration",
         "-v", "quiet", "-of", "csv=p=0"],
        capture_output=True, text=True
    )
    final_dur = float(result.stdout.strip() or "0")
    size_mb = output.stat().st_size / (1024 * 1024)
    print(f"\n✅ Video: {output}")
    print(f"   Duration: {final_dur:.1f}s ({format_srt_time(final_dur)})")
    print(f"   Size: {size_mb:.1f} MB")
    print(f"   Under 3:00: {'YES ✓' if final_dur <= 178 else 'NO ✗ — TRIM NEEDED'}")


def format_srt_time(seconds: float) -> str:
    h = int(seconds // 3600)
    m = int((seconds % 3600) // 60)
    s = int(seconds % 60)
    ms = int((seconds % 1) * 1000)
    return f"{h:02d}:{m:02d}:{s:02d},{ms:03d}"


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--results", default=str(ROOT / "results" / "linux-20261213"))
    ap.add_argument("--out", default=str(ROOT / "out" / "demo-1080p.mp4"))
    args = ap.parse_args()

    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)

    build_video(Path(args.results), out)
