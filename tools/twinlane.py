"""Twinlane's shared pieces for the pictures and the site: the palette, the
mark, a results folder read into one dict, and the charts drawn from it.

Used by tools/make_gallery.py and tools/make_site.py. Every number a chart
shows comes from the results folder it was given; nothing here is typed in.

SPDX-License-Identifier: Apache-2.0
"""
import html
import json
import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import compare_results  # noqa: E402  (the parser docs/RESULTS.md is made with)

# The palette (docs/BRAND.md). Road-paint yellow marks the safety lane and
# nothing else; green, amber and red are the tell-tales' colours.
ASPHALT, S1, S2, ROAD = "#05080B", "#0B1015", "#10161C", "#0E141A"
HAIR, HAIR2 = "#1E2730", "#2B3540"
INK, INK2, MUTE = "#F3F5F6", "#C7CED5", "#8A949E"
PAINT, GO, AMBER, STOP = "#FFD400", "#31D07C", "#FF9F1C", "#FF5A4E"

DISPLAY = "'Barlow Condensed', 'Arial Narrow', sans-serif"
TEXT = "Barlow, 'Segoe UI', sans-serif"
MONO = "'JetBrains Mono', ui-monospace, monospace"

REPO_URL = "https://github.com/DhairyaPatel-Devloper/score-aip-qnx"

LEFT_LANE = ((6, 58), (29, 58), (30.6, 6), (22, 6))      # same as tools/make_brand.py
RIGHT_LANE = ((35, 58), (58, 58), (42, 6), (33.4, 6))


def esc(s):
    return html.escape(str(s), quote=True)


def mark_svg(size=20, lane=INK, cls=""):
    """The mark, two lanes, as inline SVG (no tile)."""
    def path(pts):
        return "M" + " L".join(f"{x},{y}" for x, y in pts) + "Z"
    c = f' class="{cls}"' if cls else ""
    return (f'<svg{c} width="{size}" height="{size}" viewBox="0 0 64 64" aria-hidden="true">'
            f'<path d="{path(LEFT_LANE)}" fill="{PAINT}"/><path d="{path(RIGHT_LANE)}" fill="{lane}"/></svg>')


# ---------------------------------------------------------------- the run

def _read(folder, name):
    p = os.path.join(folder, name)
    return open(p, errors="replace").read() if os.path.exists(p) else ""


def frames_of(folder):
    p = os.path.join(folder, "drive_trace.jsonl")
    if not os.path.exists(p):
        return []
    return [json.loads(l) for l in open(p) if l.startswith("{")]


def samples_of(frames):
    """Every perception answer of the drive once, as (t, microseconds).

    Each frame carries the latest answers as a sliding window (up to 50), so
    a frame's new answers are what follows the longest overlap with the
    window before it. They are spread 20 ms apart, ending at the frame."""
    out, prev = [], []
    for f in frames:
        cur = f.get("lat", [])
        new = cur
        for k in range(len(prev) + 1):
            ov = prev[k:]
            if len(ov) <= len(cur) and cur[:len(ov)] == ov:
                new = cur[len(ov):]
                break
        for j, v in enumerate(new):
            out.append((f["t"] - (len(new) - 1 - j) * 0.02, v))
        prev = cur
    return out


def events_of(frames):
    seen, out = set(), []
    for f in frames:
        for e in f.get("events", []):
            key = (round(e["t"], 1), e["text"])
            if key not in seen:
                seen.add(key)
                out.append(e)
    return sorted(out, key=lambda e: e["t"])


def kernel_cpu(folder):
    """The 'CPU time by role' table of kernel_trace.md: {cpu: {role: pct}}."""
    rows, head = {}, None
    for line in _read(folder, "kernel_trace.md").splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if cells and cells[0] == "CPU":
            head = cells[1:]
            continue
        if head and cells and cells[0].isdigit():
            rows[int(cells[0])] = {h: float(v.rstrip("%")) for h, v in zip(head, cells[1:])}
        elif head and rows and not line.strip():
            break
    return rows


def load_run(folder):
    r = compare_results.results(folder)
    summary = _read(folder, "summary.txt")
    steps = re.findall(r"^\S+ rc=(-?\d+)", summary, re.M)
    checks = _read(folder, "check_drive.txt")
    target = _read(folder, "target.txt")
    frames = frames_of(folder)
    last = frames[-1] if frames else {}
    served = [f["perc"] for f in frames if f.get("perc", {}).get("served_prio", -1) >= 0]
    adm = re.findall(r"timing admission (\S+ \S+): (admitted|refused): p99 ([\d.]+ \S+)", _read(folder, "service.log"))
    os_line = next((l for l in target.splitlines() if l.startswith("QNX ")), "")
    return {
        "folder": folder,
        "name": os.path.basename(os.path.normpath(folder)),
        "r": r,
        "steps_ok": sum(1 for s in steps if s == "0"),
        "steps": len(steps),
        "checks_ok": checks.count("[PASS]"),
        "checks": checks.count("[PASS]") + checks.count("[FAIL]"),
        "target": os_line,
        "accel": (re.search(r"qemu accel: (\S+)", target) or [None, ""])[1],
        "frames": frames,
        "samples": samples_of(frames),
        "events": events_of(frames),
        "last": last,
        "served_prio": served[-1]["served_prio"] if served else None,
        "client_prio": served[-1].get("prio") if served else None,
        "kernel": kernel_cpu(folder),
        "admission": adm,
        "compare": _read(folder, "compare.md"),
    }


def compare_cells(run, prefix):
    """(Linux, QNX) cells of the compare.md row whose label starts with prefix."""
    for line in run["compare"].splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if len(cells) >= 3 and cells[0].startswith(prefix):
            return cells[1], cells[2]
    return "", ""


def num(run, kind, key, default=None):
    v = run["r"].get(kind, {}).get(key)
    if v is None:
        return default
    try:
        return float(v)
    except ValueError:
        return default


def fmt_ms(us, places=3):
    return f"{us / 1000:.{places}f} ms"


# --------------------------------------------------------------- the charts
# Each returns an <svg> element sized w x h (CSS px), drawn from data.

def _t(x, y, s, size=12, fill=MUTE, anchor="start", weight=400, family=TEXT, extra=""):
    return (f'<text x="{x:.1f}" y="{y:.1f}" font-family="{family}" font-size="{size}" font-weight="{weight}" '
            f'fill="{fill}" text-anchor="{anchor}"{extra}>{esc(s)}</text>')


def latency_chart(run, w, h, deadline_ms=10.0, label_events=True):
    """Every perception answer of the drive against its deadline, log scale."""
    samples = run["samples"]
    t_end = max(42.0, math.ceil(run["frames"][-1]["t"]) if run["frames"] else 42.0)
    L, R, T, B = 58, 18, 26, 34
    pw, ph = w - L - R, h - T - B
    lo, hi = math.log10(0.03), math.log10(20.0)          # ms

    def X(t):
        return L + pw * min(max(t, 0), t_end) / t_end

    def Y(ms_):
        return T + ph * (1 - (math.log10(max(ms_, 0.03)) - lo) / (hi - lo))

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" role="img">']
    o.append(f'<rect x="{L}" y="{T}" width="{pw}" height="{ph}" fill="{S1}"/>')
    for v in (0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20):
        y = Y(v)
        major = v in (0.1, 1, 10)
        o.append(f'<line x1="{L}" x2="{L + pw}" y1="{y:.1f}" y2="{y:.1f}" stroke="{HAIR2 if major else HAIR}" stroke-width="1"/>')
        if v in (0.05, 0.1, 0.5, 1, 5):
            lab = f"{v:g} ms"
            o.append(_t(L - 8, y + 4, lab, 11, MUTE, "end"))
    for t in range(0, int(t_end) + 1, 5):
        o.append(_t(X(t), T + ph + 18, f"{t} s", 11, MUTE, "middle"))
    # outages: frames answered by the fail-safe
    for f in run["frames"]:
        if f.get("perc", {}).get("unavail", 0) and f is not run["frames"][0]:
            pass
    ev = run["events"]
    crash = next((e for e in ev if e["text"].startswith("crash test")), None)
    back = next((e for e in ev if e["text"].startswith("service back after")), None)
    marks = []
    for e in ev:
        if e["kind"] == "fault" and e["text"].startswith("sensor blinded"):
            marks.append((e["t"], "sensor blinded", AMBER))
        elif e["text"].startswith("crash test"):
            marks.append((e["t"], "service killed (SIGKILL)", STOP))
        elif e["kind"] == "upgrade":
            marks.append((e["t"], "signed upgrade", GO))
        elif e["kind"] == "rollback":
            marks.append((e["t"], "rollback", AMBER))
    for t, lab, col in marks:
        x = X(t)
        o.append(f'<line x1="{x:.1f}" x2="{x:.1f}" y1="{T}" y2="{T + ph}" stroke="{col}" stroke-width="1" stroke-dasharray="2 3" opacity=".8"/>')
        if label_events:
            o.append(_t(x + 5, T + 13, lab, 11, col))
    # the points
    pts = []
    for t, us in samples:
        pts.append(f'<circle cx="{X(t):.1f}" cy="{Y(us / 1000):.1f}" r="1.35"/>')
    o.append(f'<g fill="{PAINT}" fill-opacity=".72">' + "".join(pts) + "</g>")
    # deadline
    yd = Y(deadline_ms)
    o.append(f'<line x1="{L}" x2="{L + pw}" y1="{yd:.1f}" y2="{yd:.1f}" stroke="{STOP}" stroke-width="1.5" stroke-dasharray="6 4"/>')
    o.append(_t(L - 8, yd + 4, f"{deadline_ms:g} ms", 11, STOP, "end", 600))
    o.append(_t(L + 8, yd - 7, "deadline", 11.5, STOP, "start", 600))
    # p50 / p99 / worst
    p50, p99, mx = (num(run, "drive", k, 0) / 1000 for k in ("p50_us", "p99_us", "max_us"))
    for v, lab in ((p50, f"p50 {p50:.3f} ms"), (p99, f"p99 {p99:.3f} ms")):
        y = Y(v)
        o.append(f'<line x1="{L}" x2="{L + pw}" y1="{y:.1f}" y2="{y:.1f}" stroke="{INK}" stroke-width="1" stroke-dasharray="1 3" opacity=".55"/>')
        o.append(f'<rect x="{L + pw - 92}" y="{y - 9:.1f}" width="88" height="16" fill="{S1}"/>')
        o.append(_t(L + pw - 6, y + 4, lab, 11.5, INK, "end", 600))
    worst = max(samples, key=lambda s: s[1]) if samples else None
    if worst:
        x, y = X(worst[0]), Y(worst[1] / 1000)
        o.append(f'<circle cx="{x:.1f}" cy="{y:.1f}" r="4" fill="none" stroke="{INK}" stroke-width="1.2"/>')
        o.append(_t(x + 8, y + 4, f"worst {worst[1] / 1000:.3f} ms, at {worst[0]:.1f} s", 11.5, INK, "start", 600))
    o.append("</svg>")
    return "".join(o)


CLS_COLOUR = {"CLEAR": GO, "CAUTION": AMBER, "BRAKE": STOP, "SENSOR_FAULT": AMBER, "MISS": STOP}


def drive_chart(run, w, h):
    """The drive over time: speed, the decision band, and what was done to it."""
    fr = run["frames"]
    t_end = max(42.0, math.ceil(fr[-1]["t"]) if fr else 42.0)
    L, R, T = 58, 18, 92
    band_h, gap = 14, 10
    sp_top = T
    sp_h = h - T - 34 - band_h - gap
    pw = w - L - R
    vmax = 100.0

    def X(t):
        return L + pw * min(max(t, 0), t_end) / t_end

    def Y(kmh):
        return sp_top + sp_h * (1 - kmh / vmax)

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}" role="img">']
    o.append(f'<rect x="{L}" y="{sp_top}" width="{pw}" height="{sp_h}" fill="{S1}"/>')
    for v in (0, 25, 50, 75, 100):
        y = Y(v)
        o.append(f'<line x1="{L}" x2="{L + pw}" y1="{y:.1f}" y2="{y:.1f}" stroke="{HAIR}"/>')
        o.append(_t(L - 8, y + 4, f"{v}" + (" km/h" if v == 100 else ""), 11, MUTE, "end"))
    # speed
    d = "M" + " L".join(f"{X(f['t']):.1f},{Y(f['v'] * 3.6):.1f}" for f in fr)
    o.append(f'<path d="{d}" fill="none" stroke="{INK}" stroke-width="2" stroke-linejoin="round"/>')
    # decision band
    by = sp_top + sp_h + gap
    for i, f in enumerate(fr):
        t0 = f["t"]
        t1 = fr[i + 1]["t"] if i + 1 < len(fr) else t0 + 0.1
        o.append(f'<rect x="{X(t0):.1f}" y="{by}" width="{max(X(t1) - X(t0), 0.6):.2f}" height="{band_h}" '
                 f'fill="{CLS_COLOUR.get(f["cls"], MUTE)}"/>')
    o.append(_t(L - 8, by + 11, "decision", 11, MUTE, "end"))
    for t in range(0, int(t_end) + 1, 5):
        o.append(_t(X(t), by + band_h + 18, f"{t} s", 11, MUTE, "middle"))
    # events, in two rows of flags above the chart
    picks = []
    for e in run["events"]:
        tx = e["text"]
        if e["kind"] == "reject":
            m = re.search(r"refused (\S+) .*?: (\w+)", tx)
            picks.append((e["t"], m.group(2) if m else "refused", STOP))
        elif e["kind"] == "upgrade":
            picks.append((e["t"], "signed upgrade", GO))
        elif e["kind"] == "rollback":
            picks.append((e["t"], "rollback to last-known-good", AMBER))
        elif tx.startswith("sensor blinded"):
            picks.append((e["t"], "sensor blinded", AMBER))
        elif tx.startswith("crash test"):
            picks.append((e["t"], "SIGKILL", STOP))
        elif tx.startswith("service back after"):
            out = num(run, "drive", "outage_ms")       # the run's measured outage, as everywhere else
            m = re.search(r"after (\d+) ms", tx)
            picks.append((e["t"], f"back in {out:.1f} ms" if out else (f"back in {m.group(1)} ms" if m else "back"), GO))
    rows_end = [-1e9, -1e9, -1e9]
    for t, lab, col in picks:
        x = X(t)
        width = 7 * len(lab) + 14
        row = next((i for i in range(3) if x > rows_end[i] + 6), 2)
        rows_end[row] = x + width
        y = 18 + row * 24
        o.append(f'<line x1="{x:.1f}" x2="{x:.1f}" y1="{y + 4}" y2="{by + band_h}" stroke="{col}" stroke-width="1" opacity=".5"/>')
        o.append(f'<circle cx="{x:.1f}" cy="{y}" r="4" fill="{col}"/>')
        o.append(_t(x + 8, y + 4, lab, 11.5, INK2, "start", 500))
    o.append("</svg>")
    return "".join(o)


def pair_bars(rows, w, row_h=30, unit_fmt=None, max_v=None, label_w=70):
    """Horizontal bars: rows = [(label, value, colour, text)]."""
    mv = max_v or max(v for _, v, _, _ in rows) or 1
    h = len(rows) * row_h
    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">']
    bw = w - label_w - 110
    for i, (lab, v, col, txt) in enumerate(rows):
        y = i * row_h
        o.append(_t(0, y + row_h / 2 + 5, lab, 14, INK2, "start", 600))
        o.append(f'<rect x="{label_w}" y="{y + 5}" width="{bw}" height="{row_h - 10}" fill="{S2}"/>')
        o.append(f'<rect x="{label_w}" y="{y + 5}" width="{max(bw * v / mv, 2):.1f}" height="{row_h - 10}" fill="{col}"/>')
        o.append(_t(label_w + max(bw * v / mv, 2) + 10, y + row_h / 2 + 6, txt, 17, INK, "start", 600, DISPLAY))
    o.append("</svg>")
    return "".join(o)


def cpu_bars(run, w):
    """Each CPU's time by role over the kernel trace window."""
    k = run["kernel"]
    roles = (("safety request threads", PAINT, "safety requests"), ("QM workers", INK2, "LLM workers"),
             ("other score-aip", "#5B6773", "rest of score-aip"), ("clients", "#5B6773", None),
             ("other", "#3A4652", "other"), ("idle", S2, "idle"))
    row_h, o = 34, []
    h = len(k) * row_h + 44
    o.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">')
    bx, bw = 52, w - 52
    for i, cpu in enumerate(sorted(k)):
        y = i * row_h
        o.append(_t(0, y + 20, f"CPU {cpu}", 13, INK2, "start", 600))
        x = bx
        for role, col, _ in roles:
            v = k[cpu].get(role, 0.0)
            ww = bw * v / 100.0
            if ww <= 0:
                continue
            o.append(f'<rect x="{x:.1f}" y="{y + 6}" width="{ww:.2f}" height="{row_h - 12}" fill="{col}"/>')
            if ww > 70:
                o.append(_t(x + 8, y + 22, f"{v:.1f}% {dict((r, n) for r, _, n in roles)[role] or role}", 12,
                            ASPHALT if col in (PAINT, INK2) else INK2, "start", 600))
            x += ww
    # a legend for the slivers too thin to label
    for i, (role, col, name) in enumerate(roles[:2]):
        ly = len(k) * row_h + 16 + i * 18
        o.append(f'<rect x="0" y="{ly - 9}" width="10" height="10" fill="{col}"/>')
        vals = ", ".join(f"CPU {c} {k[c].get(role, 0):.1f}%" for c in sorted(k))
        o.append(_t(16, ly, f"{name}: {vals}", 11.5, MUTE))
    o.append("</svg>")
    return "".join(o)
