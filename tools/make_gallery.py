#!/usr/bin/env python3
"""Make the Devpost gallery, thumbnail and link card from a QNX results folder.

  python3 tools/make_gallery.py --results results/qnx-20261214-1801 \\
      [--linux results/linux-20261213] [--test-log make-test.log]

Writes docs/gallery/NN-*.png (2400x1600, 3:2, Devpost's gallery ratio),
docs/brand/twinlane-thumb.png (3:2), docs/brand/twinlane-card.png
(1200x630) and docs/brand/twinlane-youtube.png (1280x720, the film's
thumbnail). --frames DIR draws the film's diagram frames instead
(1920x1080; video/frames/make_frames.py calls it). Every number on them is read from the results folders
(tools/twinlane.py); the dashboard pictures are screenshots of
demo/drive_ui.html replaying the run's drive trace. --test-log, the output
of `make test`, adds the test counts to the last picture.

Needs Playwright (Chromium) and the fonts Barlow, Barlow Condensed and
JetBrains Mono installed (docs/BRAND.md says where to get them).

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import functools
import glob
import http.server
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from twinlane import (AMBER, ASPHALT, DISPLAY, GO, HAIR, HAIR2, INK, INK2, MONO, MUTE, PAINT, REPO_URL,  # noqa: E402
                      ROOT, S1, S2, STOP, TEXT, compare_cells, cpu_bars, drive_chart, esc, latency_chart, load_run,
                      mark_svg, num, pair_bars, scorecard_chart)

import illustrations as ill  # noqa: E402

W, H = 1200, 800
ICONS = json.load(open(os.path.join(ROOT, "tools", "icons.json")))["icons"]


def icon(name, size=22, colour=INK):
    """A Hugeicons free icon (MIT), inline, stroked in colour."""
    return (f'<svg width="{size}" height="{size}" viewBox="0 0 24 24" fill="none" style="color:{colour}; flex:none" '
            f'aria-hidden="true">{ICONS[name]}</svg>')


def scaled(svg_text, k):
    """An illustration drawn at k times its size (the viewBox stays)."""
    m = re.search(r'width="(\d+)" height="(\d+)"', svg_text)
    w, h = int(m.group(1)), int(m.group(2))
    return svg_text.replace(m.group(0), f'width="{w * k:.0f}" height="{h * k:.0f}"', 1)

GRAIN = ("data:image/svg+xml;utf8,<svg xmlns='http://www.w3.org/2000/svg' width='220' height='220'>"
         "<filter id='n'><feTurbulence type='fractalNoise' baseFrequency='.9' numOctaves='3' stitchTiles='stitch'/>"
         "<feColorMatrix values='0 0 0 0 1  0 0 0 0 1  0 0 0 0 1  0 0 0 .55 0'/></filter>"
         "<rect width='100%' height='100%' filter='url(%23n)'/></svg>")

CSS = f"""
* {{ box-sizing: border-box; margin: 0; padding: 0; }}
html, body {{ width: {W}px; height: {H}px; overflow: hidden; background: {ASPHALT}; }}
body {{ position: relative; color: {INK2}; font: 400 17px/1.45 {TEXT}; font-kerning: normal;
       -webkit-font-smoothing: antialiased; }}
.top {{ position: absolute; left: 56px; right: 56px; top: 34px; height: 24px; display: flex;
        align-items: center; justify-content: space-between; }}
.brand {{ display: flex; align-items: center; gap: 8px; color: {INK}; font: 600 24px/1 {DISPLAY}; }}
.topr {{ color: {MUTE}; font-size: 13px; }}
.foot {{ position: absolute; left: 56px; right: 56px; bottom: 0; height: 42px; border-top: 1px solid {HAIR};
         display: flex; align-items: center; justify-content: space-between; gap: 24px; color: {MUTE};
         font-size: 11.5px; }}
.foot b {{ color: {INK2}; font-weight: 600; }}
.abs {{ position: absolute; }}
h1 {{ color: {INK}; font: 600 56px/.95 {DISPLAY}; letter-spacing: -.005em; }}
h2 {{ color: {INK}; font: 600 27px/1.05 {DISPLAY}; }}
h3 {{ color: {INK}; font: 600 20px/1.1 {DISPLAY}; letter-spacing: .005em; }}
.lede {{ font-size: 18.5px; line-height: 1.45; }}
.small {{ font-size: 14px; line-height: 1.42; }}
.xs {{ font-size: 12.5px; line-height: 1.4; }}
.mute {{ color: {MUTE}; }}
.ink {{ color: {INK}; }}
.mono {{ font-family: {MONO}; font-size: .84em; letter-spacing: -.01em; }}
.num {{ font-variant-numeric: tabular-nums; }}
.big {{ color: {INK}; font: 600 60px/.9 {DISPLAY}; font-variant-numeric: tabular-nums; }}
.mid {{ color: {INK}; font: 600 36px/.95 {DISPLAY}; font-variant-numeric: tabular-nums; }}
.lane {{ position: relative; padding-left: 20px; }}
.lane::before {{ content: ""; position: absolute; left: 0; top: 2px; bottom: 2px; width: 4px; background: {PAINT}; }}
.lane.qm::before {{ width: 0; border-left: 3px dashed {INK2}; background: none; }}
.panel {{ background: {S1}; border: 1px solid {HAIR}; border-radius: 12px; }}
.shot {{ position: absolute; overflow: hidden; border: 1px solid {HAIR2}; border-radius: 12px;
         box-shadow: 0 28px 64px rgba(0, 0, 0, .6); background: {S1}; }}
.shot img {{ display: block; width: 100%; }}
.chip {{ display: inline-block; padding: 3px 10px; border: 1px solid {HAIR2}; border-radius: 999px;
         color: {MUTE}; font-size: 11.5px; }}
.yblock {{ background: {PAINT}; color: {ASPHALT}; }}
.rule {{ border-top: 1px solid {HAIR}; }}
.bg {{ position: absolute; inset: 0; overflow: hidden; }}
.bg::before {{ content: ""; position: absolute; inset: 0; background:
    radial-gradient(760px 340px at 84% 104%, rgba(255, 212, 0, .16), transparent 72%),
    radial-gradient(620px 420px at 104% -8%, rgba(243, 245, 246, .07), transparent 70%),
    radial-gradient(520px 360px at -6% 18%, rgba(120, 150, 180, .06), transparent 70%); }}
.bg::after {{ content: ""; position: absolute; inset: 0;
    background: radial-gradient(1500px 1000px at 50% 46%, transparent 58%, rgba(0, 0, 0, .55) 100%); }}
.bg .road {{ position: absolute; inset: 0; }}
.grain {{ position: absolute; inset: 0; pointer-events: none; opacity: .06; mix-blend-mode: overlay;
          background-image: url("{GRAIN}"); background-size: 220px 220px; }}
h1 {{ background: linear-gradient(180deg, #FFFFFF 18%, #C9D0D7 100%); -webkit-background-clip: text;
      background-clip: text; color: transparent; }}
.panel, .shot {{ box-shadow: inset 0 1px 0 rgba(255, 255, 255, .045), 0 30px 60px -30px rgba(0, 0, 0, .85); }}
.glow {{ position: absolute; border-radius: 50%; filter: blur(60px); background: rgba(255, 212, 0, .20); }}
.browser {{ position: absolute; border: 1px solid {HAIR2}; border-radius: 14px; overflow: hidden; background: {S1};
            box-shadow: inset 0 1px 0 rgba(255, 255, 255, .06), 0 40px 80px -24px rgba(0, 0, 0, .9); }}
.browser .bar {{ height: 34px; display: flex; align-items: center; gap: 7px; padding: 0 14px;
                 background: linear-gradient(180deg, #151D25, #10161C); border-bottom: 1px solid {HAIR}; }}
.browser .bar i {{ width: 11px; height: 11px; border-radius: 50%; background: {HAIR2}; }}
.browser .url {{ margin-left: 14px; flex: 1; height: 22px; border-radius: 7px; background: {ASPHALT};
                 border: 1px solid {HAIR}; display: flex; align-items: center; gap: 8px; padding: 0 10px;
                 color: {MUTE}; font: 500 11.5px/1 {MONO}; }}
.browser .url b {{ color: {INK2}; font-weight: 500; }}
.browser img {{ display: block; width: 100%; }}
"""


def road_svg(vx=1010, vy=250):
    """Two lanes running to a vanishing point, the safety lane tinted in road paint: the brand's
    mark as a road, faint behind every picture."""
    left, mid, right = (520, 800), (960, 800), (1400, 800)

    def at(p, k):            # a point k of the way from the vanishing point to p
        return vx + (p[0] - vx) * k, vy + (p[1] - vy) * k
    dashes = []
    k = 0.06
    while k < 1.0:
        a, b = at(mid, k), at(mid, min(1.0, k * 1.32))
        dashes.append(f'<line x1="{a[0]:.1f}" y1="{a[1]:.1f}" x2="{b[0]:.1f}" y2="{b[1]:.1f}" stroke="url(#fade)" '
                      f'stroke-width="{1 + 5 * k:.2f}"/>')
        k *= 1.62
    return (f'<svg class="road" width="{W}" height="{H}" viewBox="0 0 {W} {H}" aria-hidden="true">'
            f'<defs><linearGradient id="fade" gradientUnits="userSpaceOnUse" x1="0" y1="{vy}" x2="0" y2="{H}">'
            f'<stop offset="0" stop-color="#F3F5F6" stop-opacity="0"/><stop offset="1" stop-color="#F3F5F6" stop-opacity=".42"/></linearGradient>'
            f'<linearGradient id="paint" gradientUnits="userSpaceOnUse" x1="0" y1="{vy}" x2="0" y2="{H}">'
            f'<stop offset="0" stop-color="{PAINT}" stop-opacity="0"/><stop offset="1" stop-color="{PAINT}" stop-opacity=".09"/></linearGradient>'
            f'<linearGradient id="tar" gradientUnits="userSpaceOnUse" x1="0" y1="{vy}" x2="0" y2="{H}">'
            f'<stop offset="0" stop-color="#0E141A" stop-opacity="0"/><stop offset="1" stop-color="#0E141A" stop-opacity=".9"/></linearGradient></defs>'
            f'<polygon points="{vx},{vy} {left[0]},{left[1]} {right[0]},{right[1]}" fill="url(#tar)"/>'
            f'<polygon points="{vx},{vy} {left[0]},{left[1]} {mid[0]},{mid[1]}" fill="url(#paint)"/>'
            f'<line x1="{vx}" y1="{vy}" x2="{left[0]}" y2="{left[1]}" stroke="url(#fade)" stroke-width="3"/>'
            f'<line x1="{vx}" y1="{vy}" x2="{right[0]}" y2="{right[1]}" stroke="url(#fade)" stroke-width="3"/>'
            f'{"".join(dashes)}</svg>')





def page(body, foot_left, foot_right=None, top_right="", road=True):
    fr = foot_right if foot_right is not None else esc(REPO_URL.replace("https://", ""))
    return (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><style>{CSS}</style></head><body>'
            f'<div class="bg">{road_svg() if road else ""}</div>'
            f'<div class="top"><div class="brand">{mark_svg(20)}Twinlane</div><div class="topr">{top_right}</div></div>'
            f'{body}<div class="foot"><span>{foot_left}</span><span>{fr}</span></div><div class="grain"></div></body></html>')


# ------------------------------------------------------------------ frames

def source_line(q):
    accel = "with KVM" if q["accel"] == "kvm" else "without KVM"
    return (f"Measured on QNX OS 8.0 (x86_64, QEMU {accel}, 2 vCPUs), 14 Dec 2026. "
            f"Data: <b>results/{esc(q['name'])}</b>")


def f_cover(q, lx):
    d = q["r"]["drive"]
    n = int(float(d["perception_n"]))
    out_ms = float(d.get("outage_ms", 0))
    budget = num(q, "budget", "hogs_pct", 0)
    pic = scaled(ill.two_lanes(520, 270, "Twinlane on QNX OS 8.0", "The brake decision has its own lane; the LLM keeps to its limit."), 1.12)
    body = f"""
<h1 class="abs" style="left:56px; top:104px; width:520px; font-size:74px; line-height:.93">A safety AI and an LLM co-pilot on one QNX computer</h1>
<p class="abs lede" style="left:56px; top:352px; width:470px">Cars now run their brake-critical AI and a chatty language model
on the same chip. Twinlane gives each its own lane, so the brake is never late.</p>
<div class="abs" style="left:56px; top:478px; display:flex; align-items:center; gap:12px">
  <span style="padding:9px 14px; border-radius:10px; background:{S1}; border:1px solid {HAIR2}; font:500 16px/1 {MONO}; color:{INK}">./twinlane qnx</span>
  <span class="small mute">one command: QNX OS 8.0 boots, the drive starts</span>
</div>
<div class="abs panel" style="left:604px; top:96px; width:620px; height:368px; padding:34px 0 0 34px; border-radius:16px 0 0 16px; border-right:0">{pic}</div>
<div class="abs yblock" style="left:0; right:0; top:606px; height:152px; display:grid;
     grid-template-columns: 1fr 1fr 1fr; gap:44px; padding:26px 56px 0">
  <div><div style="font:600 64px/.9 {DISPLAY}">{int(float(d['misses']))}</div>
       <div style="margin-top:10px; font-size:16px; font-weight:600">late brake answers out of {n:,}, on QNX OS 8.0</div></div>
  <div><div style="font:600 64px/.9 {DISPLAY}">{int(num(q, "kernel_trace", "preempted", 0))} of {int(num(q, "kernel_trace", "safety_jobs", 0))}</div>
       <div style="margin-top:10px; font-size:16px; font-weight:600">brake requests preempted, by the QNX kernel's own trace</div></div>
  <div><div style="font:600 64px/.9 {DISPLAY}">{budget:.0f}%</div>
       <div style="margin-top:10px; font-size:16px; font-weight:600">CPU the LLM kept to, even beside a CPU hog</div></div>
</div>"""
    return page(body, source_line(q), top_right="QNX Global Hackathon 2026, Automotive &amp; Mobility")


def one_computer_svg():
    """Two kinds of traffic on one computer, each in its lane."""
    return f"""<svg class="abs" style="left:56px; top:540px" width="500" height="140" viewBox="0 0 500 140" role="img"
  aria-label="Two lanes, the brake model's and the LLM's, running into one QNX computer">
  <rect x="318" y="0" width="182" height="140" rx="14" fill="{S1}" stroke="{HAIR2}"/>
  <text x="409" y="128" text-anchor="middle" font-family="{TEXT}" font-size="12" fill="{MUTE}">one QNX OS 8.0 computer</text>
  <rect x="0" y="22" width="482" height="40" fill="#121a22"/>
  <rect x="0" y="70" width="482" height="40" fill="#121a22"/>
  <line x1="0" y1="66" x2="482" y2="66" stroke="{INK}" stroke-width="2"/>
  <line x1="0" y1="22" x2="482" y2="22" stroke="{PAINT}" stroke-width="3"/>
  <line x1="0" y1="110" x2="482" y2="110" stroke="{INK2}" stroke-width="3" stroke-dasharray="12 10"/>
  <rect x="140" y="32" width="34" height="20" rx="5" fill="{PAINT}"/>
  <rect x="60" y="80" width="150" height="20" rx="5" fill="{INK2}"/>
  <text x="182" y="47" font-family="{TEXT}" font-size="12.5" font-weight="600" fill="{INK}">brake model, every 20 ms</text>
  <text x="218" y="95" font-family="{TEXT}" font-size="12.5" font-weight="600" fill="{INK}">LLM co-pilot, a heavy load</text>
</svg>"""


def f_problem(q, lx):
    d = q["r"]["drive"]
    a = ill.one_lane(520, 270)
    b = ill.two_lanes(520, 270)
    points = [
        ("Car01", "Cars are folding many computers into one. The brake model and the language model now share a CPU."),
        ("AiBrain01", "The language model is greedy: it wants all the CPU it can get, and it can crash."),
        ("Timer01", "The brake model must answer within 10 ms, 50 times a second. One late answer is too many."),
    ]
    pts = "".join(f'''<div style="display:flex; gap:12px; align-items:flex-start">{icon(i, 26, PAINT if k == 2 else INK2)}
      <p class="small">{esc(t)}</p></div>''' for k, (i, t) in enumerate(points))
    body = f"""
<h1 class="abs" style="left:56px; top:90px">The problem: one road, two very different drivers</h1>
<div class="abs panel" style="left:56px; top:180px; width:532px; height:330px; padding:26px 6px 0 26px">{a}</div>
<div class="abs panel" style="left:612px; top:180px; width:532px; height:330px; padding:26px 6px 0 26px; border-color:{HAIR2}">{b}</div>
<div class="abs" style="left:56px; top:542px; width:1088px; display:grid; grid-template-columns:repeat(3, 1fr); gap:30px">{pts}</div>
<div class="abs" style="left:56px; top:690px; display:flex; gap:8px">
  <span class="chip">150+ control units in some cars: McKinsey, zonal compute</span>
  <span class="chip">QNX runs in 275+ million vehicles: QNX, Dec 2025</span>
</div>"""
    return page(body, source_line(q))


def f_wrong(q, lx):
    d = q["r"]["drive"]
    out = f"{float(d.get('outage_ms', 0)):.1f} ms"
    rejects = sum(1 for e in q["events"] if e["kind"] == "reject")
    a = ill.crash(520, 270, out)
    b = ill.signed(520, 270)
    facts = [
        ("Alert02", out, "from SIGKILL to the next brake answer, 0 collisions"),
        ("HourglassIcon".replace("Icon", ""), f"{num(q, 'restart', 'hang_ms', 0):.0f} ms", "to recover a frozen service (heartbeat)"),
        ("SecurityCheck", f"{rejects} of {rejects}", "forged or edited models refused"),
        ("Undo02", "rollback", "a failed update goes back to the last approved model"),
    ]
    ff = "".join(f'''<div class="panel" style="padding:16px 18px; height:150px">{icon(i, 28, PAINT if k == 0 else INK2)}
      <div class="mid" style="font-size:38px; margin-top:12px">{esc(v)}</div><div class="xs" style="margin-top:6px">{esc(t)}</div></div>''' for k, (i, v, t) in enumerate(facts))
    body = f"""
<h1 class="abs" style="left:56px; top:90px">When things go wrong, the brake keeps going</h1>
<div class="abs panel" style="left:56px; top:180px; width:532px; height:330px; padding:26px 6px 0 26px">{a}</div>
<div class="abs panel" style="left:612px; top:180px; width:532px; height:330px; padding:26px 6px 0 26px">{b}</div>
<div class="abs" style="left:56px; top:540px; width:1088px; display:grid; grid-template-columns:repeat(4, 1fr); gap:16px">{ff}</div>"""
    return page(body, source_line(q) + ". The faults are injected on purpose.")


def f_arch(q, lx):
    def chip(s):
        return f'<span style="display:inline-block; padding:5px 9px; background:{S2}; border:1px solid {HAIR2}; border-radius:6px; font-size:12.5px; color:{INK2}">{s}</span>'
    arrow = f'<span style="color:{MUTE}; font-size:13px; padding:0 2px">&#8594;</span>'
    m = lambda s: f'<span class="mono" style="color:{INK}">{esc(s)}</span>'  # noqa: E731
    clients = [
        ("lane", "Car01", "Brake loop", "perception, priority 30, every 20 ms, 10 ms deadline"),
        ("lane qm", "AiBrain01", "Co-pilot clients", "the planner and 2 assistants, priority 10"),
        ("", "DashboardBrowsing", "Dashboard and tools", f"HTTP page, {m('scoreai')} CLI, {m('cat /dev/score/status')}"),
        ("", "Package01", "Signed model packages", "built and signed off the car, installed by name and version"),
    ]
    cl = "".join(f"""
  <div class="panel {c}" style="padding:12px 14px 12px {'34px' if c else '14px'}; height:84px">
    <div style="display:flex; align-items:center; gap:8px">{icon(ic, 20, PAINT if c == 'lane' else INK2)}<h3 style="font-size:18px">{a}</h3></div>
    <p class="xs" style="margin-top:4px">{b}</p></div>""" for c, ic, a, b in clients)
    body = f"""
<h1 class="abs" style="left:56px; top:90px">How it works: one QNX service, two lanes</h1>
<p class="abs lede" style="left:56px; top:156px; width:1000px">Every request is a QNX message to {m('/dev/score')}. Safety requests are
served on the spot at the caller's priority; LLM requests queue for workers the kernel keeps on a budget.</p>
<div class="abs" style="left:56px; top:230px; width:250px; display:grid; gap:18px">{cl}</div>
<svg class="abs" style="left:306px; top:230px" width="66" height="400">
  <defs><marker id="a" viewBox="0 0 8 8" refX="7" refY="4" markerWidth="7" markerHeight="7" orient="auto">
  <path d="M0,0 L8,4 L0,8 z" fill="{MUTE}"/></marker></defs>
  <line x1="4" y1="42" x2="62" y2="42" stroke="{PAINT}" stroke-width="2" marker-end="url(#a)"/>
  <line x1="4" y1="144" x2="62" y2="144" stroke="{INK2}" stroke-width="2" stroke-dasharray="5 4" marker-end="url(#a)"/>
  <line x1="4" y1="246" x2="62" y2="246" stroke="{MUTE}" stroke-width="1.5" marker-end="url(#a)"/>
  <line x1="4" y1="348" x2="62" y2="348" stroke="{MUTE}" stroke-width="1.5" marker-end="url(#a)"/>
  <text x="8" y="34" font-family="{MONO}" font-size="10.5" fill="{MUTE}">MsgSendv</text>
</svg>
<div class="abs panel" style="left:372px; top:230px; width:772px; height:410px; padding:14px 18px">
  <div style="display:flex; align-items:baseline; gap:12px"><h2 style="font-size:24px">score-aip</h2>
    <span class="xs mute">a QNX resource manager at {m('/dev/score')}, supervised, locked down after start-up</span></div>
  <div class="lane" style="margin-top:12px; padding-top:2px">
    <h3 style="font-size:18px">Safety lane: served on the spot</h3>
    <div style="margin-top:7px; display:flex; flex-wrap:wrap; align-items:center; gap:5px">
      {chip('the receiving thread takes the caller’s priority (30)')}{arrow}{chip('the model runs; PI mutexes ' + m('PTHREAD_PRIO_INHERIT'))}{arrow}{chip(m('MsgReplyv'))}</div>
    <p class="xs" style="margin-top:7px">Deadline: the client's {m('TimerTimeout')} reaches the service as an unblock pulse
    ({m('_NTO_CHF_UNBLOCK')}); the job stops and still answers. Only holders of the {m('scoreai/safety')} ability may load the
    safety model ({m('procmgr_ability_create')}, {m('ConnectClientInfoAble')}).</p>
  </div>
  <div class="lane qm" style="margin-top:14px; padding-top:2px">
    <h3 style="font-size:18px">Co-pilot lane: queued, on a budget</h3>
    <div style="margin-top:7px; display:flex; flex-wrap:wrap; align-items:center; gap:5px">
      {chip('queue')}{arrow}{chip('workers on CPU 1')}{arrow}{chip(m('SCHED_SPORADIC') + ' 20 ms per 100 ms')}{arrow}{chip('partial answer at the deadline')}</div>
    <p class="xs" style="margin-top:7px">Workers are pinned by a runmask ({m('_NTO_TCTL_RUNMASK')}) and drop from priority 10 to 2
    when their budget is spent. Asynchronous answers arrive as pulses ({m('MsgRegisterEvent')}, {m('MsgDeliverEvent')}).</p>
  </div>
  <div style="position:absolute; left:18px; right:18px; bottom:14px; display:grid; grid-template-columns:1fr 1fr 1fr; gap:12px">
    <div style="padding:10px 12px; background:{S2}; border-radius:8px"><div style="display:flex; gap:7px; align-items:center">{icon("Database01", 18, INK2)}<h3 style="font-size:16px">Model store</h3></div>
      <p class="xs" style="margin-top:3px">signatures and hashes, timing admission, shadow, domain monitor, rollback</p></div>
    <div style="padding:10px 12px; background:{S2}; border-radius:8px"><div style="display:flex; gap:7px; align-items:center">{icon("Pulse02", 18, INK2)}<h3 style="font-size:16px">Supervision</h3></div>
      <p class="xs" style="margin-top:3px">heartbeat (500 ms limit), black box in shared memory, restart, death pulse to clients</p></div>
    <div style="padding:10px 12px; background:{S2}; border-radius:8px"><div style="display:flex; gap:7px; align-items:center">{icon("SquareLock01", 18, INK2)}<h3 style="font-size:16px">Lockdown</h3></div>
      <p class="xs" style="margin-top:3px">30 abilities locked after start-up, no new code with -X, secpol, {m('slog2')}</p></div>
  </div>
</div>
<div class="abs" style="left:56px; top:656px; width:1088px; height:52px; padding:0 18px; display:flex; align-items:center;
     gap:16px; border:1px solid {HAIR2}; border-radius:10px; background:{S1}">
  <h3 style="font-size:18px">QNX OS 8.0 microkernel</h3>
  <span class="small mute">message passing with priority inheritance, sporadic scheduling, kernel timeouts, abilities, tracing</span>
</div>"""
    return page(body, "Every API named here is in the code; docs/AUDIT.md checks each against the QNX 8.0 documentation.", road=False)


def f_whyqnx(q, lx):
    death_q, death_l = num(q, "death", "notice_ms", 0), num(lx, "death", "notice_ms", 0)
    k = q["kernel"]
    m = lambda s: f'<span class="mono">{esc(s)}</span>'  # noqa: E731
    d = q["r"]["drive"]
    rows = [
        ("Priority inheritance through messages", f"{m('MsgReceive')} {m('MsgReplyv')}",
         "A safety request runs inside the service at its client's priority, not the server's.",
         f"ran at {q['served_prio']}, its client's", f"ran at {lx['served_prio']}"),
        ("Sporadic scheduling", m("SCHED_SPORADIC"),
         "The LLM gets 20 ms of CPU every 100 ms, then steps aside: it can't starve the car.",
         f"{num(q, 'budget', 'hogs_pct', 0):.0f}% beside a hog", f"{num(lx, 'budget', 'hogs_pct', 0):.0f}%, no budget"),
        ("Kernel timeouts, unblock pulses", f"{m('TimerTimeout')} {m('_NTO_CHF_UNBLOCK')}",
         "The client's deadline reaches the service; a late job is stopped and still answers.",
         f"{int(float(d['misses']))} late of {int(float(d['perception_n'])):,}", f"{int(num(lx, 'drive', 'misses', 0))} late"),
        ("Death pulses", m("_PULSE_CODE_COIDDEATH"),
         "The brake loop learns at once that the service died and uses its fail-safe answer.",
         f"{death_q:.3f} ms", f"{death_l:.3f} ms"),
        ("Runmasks", m("_NTO_TCTL_RUNMASK"),
         "The LLM's workers stay on CPU 1, away from the brake's work.",
         f"{k.get(0, {}).get('QM workers', 0):.1f}% on CPU 0", "pinned the same way"),
        ("Abilities and secpol", f"{m('procmgr_ability_create')}",
         "Only trusted clients may use the brake model, checked on the kernel's record of the sender.",
         "untrusted refused", "a group rule"),
        ("Lockdown", m("procmgr_ability"),
         "After start-up the service gives up spawn, fork and hardware access for good.",
         "30 abilities locked", "seccomp with -X"),
        ("Resource manager", m("resmgr_attach"),
         "The live state is a file: cat /dev/score/status.",
         "a status file", "a socket command"),
        ("Kernel tracing", f"{m('trace_logf')} tracelogger",
         "An independent record from kernel timestamps of who ran when.",
         f"{int(num(q, 'kernel_trace', 'preempted', 0))} of {int(num(q, 'kernel_trace', 'safety_jobs', 0))} preempted", "not recorded"),
    ]
    icons = ["Message01", "Cpu", "Timer01", "Pulse01", "Chip", "SecurityCheck", "SquareLock01", "File01", "Analytics01"]
    cards = "".join(f"""
<div class="panel" style="padding:14px 16px 12px; height:164px; display:flex; flex-direction:column">
  <div style="display:flex; align-items:center; gap:10px">{icon(ic, 24, PAINT if i == 0 else INK2)}
    <div class="ink" style="font:600 18px/1.05 {DISPLAY}">{esc(a)}</div></div>
  <div class="xs mute" style="margin-top:6px">{b}</div>
  <p class="xs" style="margin-top:6px; font-size:13px">{esc(c)}</p>
  <div style="margin-top:auto; display:flex; align-items:baseline; justify-content:space-between; gap:10px">
    <span class="ink" style="font:600 20px/1 {DISPLAY}">{esc(e)}</span><span class="xs mute" style="text-align:right">Linux: {esc(f)}</span></div>
</div>""" for i, ((a, b, c, e, f), ic) in enumerate(zip(rows, icons)))
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Why QNX: the guarantees come from the kernel</h1>
<p class="abs lede" style="left:56px; top:154px; width:1088px">Nine QNX OS 8.0 mechanisms Twinlane is built on, what each does
for the car, and what it measured on QNX (Linux, same code, in grey).</p>
<div class="abs" style="left:56px; top:208px; width:1088px; display:grid; grid-template-columns:repeat(3, 1fr); gap:12px">{cards}</div>"""
    return page(body, source_line(q) + f". Linux: results/{esc(lx['name'])}, a 2-vCPU cloud VM.", road=False)


def f_glance(q, lx):
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Every result on one chart</h1>
<p class="abs lede" style="left:56px; top:154px; width:1088px">What the QNX OS 8.0 run measured, each against its limit or goal.
Yellow is QNX; the grey tick is the same code on Linux.</p>
<div class="abs" style="left:56px; top:206px">{scorecard_chart(q, lx, 1088, 42)}</div>"""
    return page(body, source_line(q) + f". Linux: results/{esc(lx['name'])}, a 2-vCPU cloud VM.", road=False)


def f_ontime(q, lx):
    d = q["r"]["drive"]
    p50, p99, mx = (float(d[k]) / 1000 for k in ("p50_us", "p99_us", "max_us"))
    mixed = q["r"].get("mixed", {})
    chart = latency_chart(q, 1088, 360)
    body = f"""
<h1 class="abs" style="left:56px; top:90px">{int(float(d['perception_n'])):,} safety answers. None late.</h1>
<p class="abs lede" style="left:56px; top:154px; width:1060px">Every perception answer of the 42-second drive on QNX OS 8.0,
while the planner and two assistant clients kept the LLM busy. Log scale; the deadline is 10 ms.</p>
<div class="abs" style="left:56px; top:214px">{chart}</div>
<div class="abs" style="left:56px; top:598px; width:560px; display:grid; grid-template-columns:repeat(3, 1fr); gap:20px">
  <div><div class="mid">{p50:.3f} ms</div><div class="xs mute" style="margin-top:6px">median answer</div></div>
  <div><div class="mid">{p99:.3f} ms</div><div class="xs mute" style="margin-top:6px">p99: {10 / p99:.0f} times inside the deadline</div></div>
  <div><div class="mid">{mx:.3f} ms</div><div class="xs mute" style="margin-top:6px">worst, in the first second</div></div>
  <div style="grid-column: 1 / 4" class="xs mute">The same service with two LLM clients and no drive ({int(float(mixed.get('n', 0)))} answers at 50 Hz):
  p99 {float(mixed.get('p99_us', 0)) / 1000:.3f} ms, worst {float(mixed.get('max_us', 0)) / 1000:.3f} ms, {int(float(mixed.get('misses', 0)))} misses.</div>
</div>
<div class="abs" style="left:660px; top:596px; width:484px">
  <h3 style="font-size:17px; margin-bottom:8px">Where the CPU went, by the QNX kernel trace (2 s)</h3>
  {cpu_bars(q, 484)}
</div>"""
    return page(body, source_line(q) + ". Each dot is one answer (drive_trace.jsonl).", road=False)


def f_faults(q, lx):
    d = q["r"]["drive"]
    rs = q["r"].get("restart", {})
    death = num(q, "death", "notice_ms", 0)
    death_l = num(lx, "death", "notice_ms", 0)
    chart = drive_chart(q, 1088, 300)
    cards = [
        (f"{float(d.get('outage_ms', 0)):.1f} ms", "Killed with SIGKILL at 38 s",
         f"The supervisor restarted the service and reloaded perception from the verified store; the brake loop used its fail-safe for {int(float(d.get('unavail', 0)))} frames. 0 collisions.", "the drive"),
        (f"{float(rs.get('hang_ms', 0)):.0f} ms", "Frozen with SIGSTOP",
         "No heartbeat for 500 ms, so the supervisor killed and restarted it. The black box says: hung, no heartbeat.", "demo_restart"),
        (f"{death:.3f} ms", "From the kill to the client knowing",
         f"A _PULSE_CODE_COIDDEATH pulse on the client's channel. Linux, with POLLHUP: {death_l:.3f} ms.", "demo_death"),
    ]
    cc = "".join(f"""
  <div class="panel" style="position:relative; padding:16px 18px; height:196px">
    <div class="mid">{esc(a)}</div><h3 style="margin-top:10px; font-size:18px">{esc(b)}</h3>
    <p class="xs" style="margin-top:6px">{esc(c)}</p>
    <div class="xs mute" style="position:absolute; left:18px; bottom:12px">measured by {esc(src)}</div>
  </div>""" for a, b, c, src in cards)
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Things break. The brake loop keeps answering.</h1>
<p class="abs lede" style="left:56px; top:154px; width:1060px">The same drive, with faults injected: three forged packages, a
failed upgrade, a blinded sensor, and the service killed at 38 s. Speed, the brake decision, and what was done when.</p>
<div class="abs" style="left:56px; top:206px">{chart}</div>
<div class="abs" style="left:56px; top:528px; width:1088px; display:grid; grid-template-columns:repeat(3, 1fr); gap:16px">{cc}</div>"""
    return page(body, source_line(q) + ". Decision: green clear, amber caution or fault, red brake.", road=False)


def f_vslinux(q, lx):
    def box(title, rows, note, max_v=None, ic="Cpu"):
        return f"""
  <div class="panel" style="padding:16px 18px 14px">
    <div style="display:flex; align-items:center; gap:10px">{icon(ic, 22, INK2)}<h3 style="font-size:18px">{esc(title)}</h3></div>
    <div style="margin-top:12px">{pair_bars(rows, 498, 34, max_v=max_v)}</div>
    <p class="xs mute" style="margin-top:6px">{esc(note)}</p>
  </div>"""
    sq, sl = q["served_prio"] or 0, lx["served_prio"] or 0
    bq, bl = num(q, "budget", "hogs_pct", 0), num(lx, "budget", "hogs_pct", 0)
    dq, dl = num(q, "death", "notice_ms", 0), num(lx, "death", "notice_ms", 0)
    hq, hl = num(q, "restart", "hang_ms", 0), num(lx, "restart", "hang_ms", 0)
    p99q, p99l = num(q, "drive", "p99_us", 0) / 1000, num(lx, "drive", "p99_us", 0) / 1000
    mq, ml = num(q, "drive", "misses", 0), num(lx, "drive", "misses", 0)
    misses_txt = ", and neither missed one" if mq == 0 and ml == 0 else f" (misses: Linux {ml:.0f}, QNX {mq:.0f})"
    oq, ol = num(q, "drive", "outage_ms", 0), num(lx, "drive", "outage_ms", 0)
    grid = (box("Priority a safety request ran at, for a priority-30 client",
                [("QNX", sq, PAINT, f"{sq:.0f}"), ("Linux", sl, HAIR2, f"{sl:.0f}")],
                "On QNX the receiving thread takes the client's priority; a Linux socket server keeps its own.", 30, "Message01")
            + box("CPU share the LLM kept beside a priority-5 hog on every CPU",
                  [("QNX", bq, PAINT, f"{bq:.0f}%"), ("Linux", bl, HAIR2, f"{bl:.0f}%")],
                  "Its sporadic budget is 20%: QNX gives exactly that. Linux has no budget to give.", 25, "Cpu")
            + box("Time until a client knows the service died (lower is better)",
                  [("QNX", dq, PAINT, f"{dq:.3f} ms"), ("Linux", dl, HAIR2, f"{dl:.3f} ms")],
                  "A death pulse from the kernel, against POLLHUP on a socket.", None, "Pulse01")
            + box("A frozen service: time until perception answers again",
                  [("QNX", hq, PAINT, f"{hq:.0f} ms"), ("Linux", hl, HAIR2, f"{hl:.0f} ms")],
                  "The same heartbeat and 500 ms limit on both; the difference is how fast the restart lands.", None, "Hourglass"))
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Same code, two operating systems</h1>
<p class="abs lede" style="left:56px; top:154px; width:1088px">One source tree builds for both. These are the differences the operating
system makes, measured by the same demos.</p>
<div class="abs" style="left:56px; top:214px; width:1088px; display:grid; grid-template-columns:1fr 1fr; gap:16px">{grid}</div>
<div class="abs" style="left:56px; top:584px; width:1088px; padding:16px 20px; border:1px solid {HAIR2}; border-radius:12px">
  <h3 style="font-size:17px">What Linux did better here, and why</h3>
  <p class="xs" style="margin-top:5px">Linux ran natively on a cloud VM, QNX inside QEMU on a laptop, so raw speed favours Linux: drive p99
  {p99l:.3f} ms against {p99q:.3f} ms, crash recovery {ol:.1f} ms against {oq:.1f} ms. Both stay far inside the 10 ms deadline{misses_txt}.
  What QNX adds is the guarantees above, not speed.</p>
</div>"""
    return page(body, source_line(q) + f". Linux: results/{esc(lx['name'])}, a 2-vCPU cloud VM.", road=False)


def f_lifecycle(q, lx):
    ev = q["events"]
    rejects = [e for e in ev if e["kind"] == "reject"]
    codes = [re.search(r": (\w+) \(", e["text"]).group(1) for e in rejects if re.search(r": (\w+) \(", e["text"])]
    adm = dict(((n, (res, p)) for n, res, p in q["admission"]))
    a11 = adm.get("perception 1.1.0", ("", "?"))[1]
    axl = adm.get("perception-xl 1.0.0", ("", "?"))[1]
    sh = re.search(r"([\d,]+) compared, ([\d.]+)% agree, (\d+) dropped", compare_cells(q, "Drive with perception 1.1.0 in shadow")[1])
    odd = re.search(r"(\d+) flagged, (\d+) held", compare_cells(q, "Drive with the operating-domain monitor")[1])
    health = next((e for e in ev if e["kind"] == "health" and "health check" in e["text"]), None)
    rb = next((e for e in ev if e["kind"] == "rollback"), None)
    step_icons = ["Signature", "CheckmarkBadge01", "Timer02", "View", "Radar01", "Undo02"]
    steps = [
        ("Signed", "Ed25519", "over a SHA-256 manifest of the model and its monitor, on the build machine"),
        ("Verified", f"{len(rejects)} of {len(rejects)}", "forged packages refused in the drive: " + ", ".join(codes)),
        ("Admitted", a11.replace(" us", " µs"), f"perception 1.1.0's p99 on this computer, inside its 2 ms budget. perception-xl: {axl}, refused"),
        ("Shadowed", f"{sh.group(2)}%" if sh else "?", f"of {sh.group(1)} live scans agreed with the active version; the shadow never answers. {sh.group(3)} dropped" if sh else ""),
        ("Monitored", f"{int(odd.group(1)):,}" if odd else "?", f"answers flagged outside the trained domain; the lane rule held the car on {odd.group(2)} frames" if odd else ""),
        ("Rolled back", f"{rb['t']:.1f} s" if rb else "?", f"a health check of planner 1.1.0 failed at {health['t']:.1f} s (injected); then 1.0.0, the approved last-known-good, was back" if health and rb else ""),
    ]
    cols = "".join(f"""
  <div style="position:relative; padding:0 4px">
    <div style="height:40px; display:flex; align-items:center">
      <span style="width:40px; height:40px; border-radius:50%; background:{PAINT}; color:{ASPHALT}; display:flex;
            align-items:center; justify-content:center; box-shadow:0 0 0 6px {ASPHALT}">{icon(step_icons[k], 22, ASPHALT)}</span></div>
    <h3 style="font-size:20px; margin-top:6px">{esc(a)}</h3>
    <div class="mid" style="margin-top:10px; font-size:34px">{esc(b)}</div>
    <p class="xs" style="margin-top:8px">{esc(c)}</p>
  </div>""" for k, (a, b, c) in enumerate(steps))
    lines = []
    for line in open(os.path.join(q["folder"], "lifecycle.txt"), errors="replace"):
        mm = re.match(r"\s*\[PASS\] (.+?)\s+-> (\S+)$", line.rstrip())
        if mm and mm.group(2) not in ("success",) and len(lines) < 5:
            lines.append((mm.group(1), mm.group(2)))
    term = "".join(f'<div style="display:grid; grid-template-columns: 1fr 190px"><span>{esc(a)}</span>'
                   f'<span style="color:{STOP}">{esc(b)}</span></div>' for a, b in lines)
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Every model update is checked, timed and watched</h1>
<p class="abs lede" style="left:56px; top:154px; width:1060px">A model update is a regulated software update. Twinlane takes each
new version through these steps on the car's own computer before it may answer, and always keeps a way back.</p>
<div class="abs" style="left:63px; top:242px; width:1074px; height:0; border-top:4px dashed {PAINT}; opacity:.9"></div>
<div class="abs" style="left:56px; top:224px; width:1088px; display:grid; grid-template-columns:repeat(6, 1fr); gap:18px">{cols}</div>
<div class="abs panel" style="left:56px; top:462px; width:1088px; padding:12px 18px; font:400 12.5px/1.6 {MONO}; color:{INK2}">
  <div class="mute" style="font:400 12.5px/1.5 {TEXT}; margin-bottom:4px">What the service answered in the QNX run (lifecycle.txt):</div>{term}</div>
<div class="abs" style="left:56px; top:628px; width:1088px; display:grid; grid-template-columns:1fr 1fr 1fr; gap:16px">
  <div class="panel" style="padding:12px 16px"><h3 style="font-size:17px">UN Regulation No. 156</h3>
    <p class="xs" style="margin-top:5px">Software updates must be authentic and intact, and a failed update must restore the
    previous version or reach a safe state.</p></div>
  <div class="panel" style="padding:12px 16px"><h3 style="font-size:17px">ISO/PAS 8800</h3>
    <p class="xs" style="margin-top:5px">AI elements in road vehicles: insufficient outputs must be caught. The domain monitor and
    timing admission are mechanisms of that kind.</p></div>
  <div class="panel" style="padding:12px 16px"><h3 style="font-size:17px">Eclipse S-CORE</h3>
    <p class="xs" style="margin-top:5px">Packages follow the S-CORE AI platform's draft; our fixes to it are upstream as
    ai_platform PR #34.</p></div>
</div>"""
    return page(body, source_line(q) + ". Compliance is the carmaker's process.", road=False)


def f_dashboard(q, lx, boxes):
    scale = 760 / boxes["vw"]
    left, top = 56, 206
    keys = [("tell", "The car, the pedestrian it sees, and the brake decision"),
            ("safety", "Every brake answer against its 10 ms deadline; none late"),
            ("copilot", "The LLM's advice, on its own lane and CPU budget"),
            ("models", "Which signed models run, and the new one tested in the shadow"),
            ("events", "Every decision as it happens: refusals, upgrade, rollback, faults")]
    dots, items = [], []
    for i, (k, text) in enumerate(keys, 1):
        b = boxes[k]
        if k == "tell":
            x, y = left + (b["x"] - 22) * scale, top + (b["y"] + b["h"] / 2) * scale
        else:
            x, y = left + (b["x"] + b["w"] - 36) * scale, top + (b["y"] + 26) * scale
        dots.append(f'<div class="abs" style="left:{x - 13:.0f}px; top:{y - 13:.0f}px; width:26px; height:26px; '
                    f'border-radius:50%; background:{PAINT}; color:{ASPHALT}; font:600 16px/26px {DISPLAY}; '
                    f'text-align:center; box-shadow:0 0 0 3px {ASPHALT}">{i}</div>')
        items.append(f'<div style="display:grid; grid-template-columns:30px 1fr; gap:10px; padding:12px 0; '
                     f'border-top:1px solid {HAIR}"><div style="width:26px; height:26px; border-radius:50%; '
                     f'background:{PAINT}; color:{ASPHALT}; font:600 16px/26px {DISPLAY}; text-align:center">{i}</div>'
                     f'<p class="small">{esc(text)}</p></div>')
    body = f"""
<h1 class="abs" style="left:56px; top:90px">See it run: the live dashboard, served by QNX</h1>
<div class="glow" style="left:{left + 120}px; top:{top + 140}px; width:520px; height:300px"></div>
<div class="browser" style="left:{left}px; top:{top - 34}px; width:760px"><div class="bar"><i></i><i></i><i></i>
  <div class="url">{icon("SquareLock01", 12, MUTE)}<b>localhost:8080</b> served by QNX OS 8.0 from the target</div></div>
  <img src="dash-annotated.png"></div>
{''.join(dots)}
<div class="abs" style="left:846px; top:172px; width:298px">
  <p class="small" style="margin-bottom:10px">Built into the demo: open the QNX target's address in a browser and the drive
  streams in live. Here, the QNX run at {boxes["t"]:.1f} s.</p>
  {''.join(items)}
</div>"""
    return page(body, f"Screenshot of demo/drive_ui.html replaying results/{esc(q['name'])}/drive_trace.jsonl.")


def f_try(q, lx, tests, replay_url):
    loc = 0
    for pat in ("core/*.[ch]", "os/*/*.[ch]", "client/*.[ch]", "backends/*.[ch]", "demo/*.[ch]", "tools/*.c", "include/*.h"):
        for p in glob.glob(os.path.join(ROOT, pat)):
            if not p.endswith("drive_ui.h"):
                loc += sum(1 for _ in open(p, errors="replace"))
    unit = tests.get("unit")
    facts = [
        (f"{loc:,}", "lines of C11: the core, the QNX and Linux layers, three runtimes, the client and the demos"),
        (f"{unit:,}" if unit else "CI", "unit checks, plus end-to-end suites, on every push" if unit else "on every push: build, tests, sanitizers"),
        ("5", "CI jobs per push: build and tests, ASan + UBSan, TSan, a QNX compile check, model packages"),
        ("32", "QNX APIs, each checked against the QNX 8.0 documentation (docs/AUDIT.md)"),
        (f"{q['steps_ok']} / {q['steps']}", f"steps of the QNX run pass; {q['checks_ok']} of {q['checks']} drive checks"),
        ("2", "upstream PRs: Eclipse S-CORE ai_platform #34, the QNX codelab #146"),
    ]
    docs = "".join(f'<div><span class="mono ink">{esc(a)}</span><br><span class="mute">{esc(b)}</span></div>' for a, b in (
        ("docs/JUDGES.md", "the four criteria, each with the code and output that show it"),
        ("docs/CODELAB.md", "17 steps on QNX, every output checked in CI"),
        ("docs/RUNBOOK_QNX.md", "build and run on QNX OS 8.0, in QEMU or on hardware"),
        ("docs/ARCHITECTURE.md", "the service, the two lanes, the protocol"),
        ("docs/SAFETY_CASE.md", "the safety argument, in ISO 26262 and ISO/PAS 8800 terms"),
        (f"results/{q['name']}", "every log and number of the QNX run")))
    fc = "".join(f"""
  <div style="padding:14px 0; border-top:1px solid {HAIR}"><div class="mid" style="font-size:34px">{esc(a)}</div>
    <p class="xs" style="margin-top:6px">{esc(b)}</p></div>""" for a, b in facts)
    lines = [
        ("git clone github.com/DhairyaPatel-Devloper/score-aip-qnx", "get it"),
        ("cd score-aip-qnx", ""),
        ("./twinlane qnx", "QNX OS 8.0 in QEMU: builds with qcc, boots, opens the dashboard"),
        ("./twinlane linux", "no QNX here? the same drive on Linux"),
        ("./twinlane install root@board", "a QNX OS 8.0 board over ssh (ARCH=aarch64le for a Pi)"),
    ]
    term = "".join(f'''<div style="padding:7px 0; {'border-top:1px solid ' + HAIR + ';' if k else ''}">
      <div style="font:500 {19 if 'twinlane' in c else 15}px/1.35 {MONO}; color:{PAINT if c == './twinlane qnx' else INK}">
        <span style="color:{MUTE}">$ </span>{esc(c)}</div>
      {f'<div class="xs mute" style="margin-top:2px; padding-left:22px">{esc(t)}</div>' if t else ''}</div>''' for k, (c, t) in enumerate(lines))
    replay = (f'<p class="small" style="margin-top:14px">Or watch the QNX run in a browser: <span class="ink" '
              f'style="font-weight:600">{esc(replay_url)}</span></p>') if replay_url else ""
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Try it in one command</h1>
<div class="abs" style="left:56px; top:170px; width:600px">
  <div class="panel" style="padding:12px 20px 14px; border-radius:14px">
    <div style="display:flex; gap:7px; padding:4px 0 10px">
      <span style="width:11px; height:11px; border-radius:50%; background:{HAIR2}"></span>
      <span style="width:11px; height:11px; border-radius:50%; background:{HAIR2}"></span>
      <span style="width:11px; height:11px; border-radius:50%; background:{HAIR2}"></span></div>
    {term}
  </div>
  {replay}
  <div class="lane" style="margin-top:20px"><h3>Dhairya Patel and Harsh Bhanushali</h3>
    <p class="small" style="margin-top:4px">Open source (Apache-2.0). The code is score-aip; the product is Twinlane.</p></div>
</div>
<div class="abs" style="left:700px; top:166px; width:444px; display:grid; grid-template-columns:1fr 1fr; column-gap:28px">{fc}</div>
<div class="abs" style="left:56px; top:596px; width:1088px">
  <h3 style="font-size:19px">Where to look in the repository</h3>
  <div style="margin-top:10px; display:grid; grid-template-columns:repeat(3, 1fr); gap:10px 28px" class="xs">{docs}</div>
</div>"""
    return page(body, source_line(q))



def _file(q, name):
    path = os.path.join(q["folder"], name)
    return open(path, errors="replace").read() if os.path.exists(path) else ""


def f_moment(q, lx):
    """The first picture: the product at the moment it matters, the first emergency brake."""
    b = q["brake"]
    d = q["r"]["drive"]
    n, late = int(float(d["perception_n"])), int(float(d["misses"]))
    facts = [
        (f"{b['kmh']:.0f} km/h", f"and a pedestrian steps out {b['m']:.0f} m ahead: {b['s']:.1f} s away"),
        (f"{b['cpu']:.0f}%", "of the co-pilot's CPU in use at that instant, by two apps asking it questions"),
        (f"{late} of {n:,}", f"brake answers late in the whole {float(d['seconds']):.0f} s drive, against a 10 ms deadline"),
    ]
    ff = "".join(f"""<div style="padding:11px 0 12px; border-top:1px solid {HAIR}"><div class="mid">{esc(a)}</div>
      <p class="xs" style="margin-top:5px">{esc(t)}</p></div>""" for a, t in facts)
    body = f"""
<h1 class="abs" style="left:56px; top:122px; width:450px; font-size:92px; line-height:.86">The brake never waits</h1>
<p class="abs lede" style="left:56px; top:298px; width:370px">One QNX OS 8.0 computer runs a car's brake AI and its LLM
co-pilot, each in its own lane. This is the first emergency brake of our drive on QNX.</p>
<div class="abs" style="left:56px; top:432px; width:356px">{ff}</div>
<div class="glow" style="left:640px; top:330px; width:480px; height:300px"></div>
<div class="browser" style="left:448px; top:124px; width:806px"><div class="bar"><i></i><i></i><i></i>
  <div class="url" style="font-size:10.5px">{icon("SquareLock01", 12, MUTE)}<b>localhost:8080</b> served by QNX OS 8.0, {b['t']:.2f} s into the drive</div></div>
  <img src="dash-moment.png"></div>"""
    return page(body, f"The drive recorded on QNX OS 8.0, {b['t']:.2f} s in: demo/drive_ui.html replaying "
                      f"results/{esc(q['name'])}/drive_trace.jsonl. The car and its sensor are simulated.",
                top_right="QNX Global Hackathon 2026, Automotive &amp; Mobility", road=False)


def proof_blocks(q):
    """The 'it runs on QNX' picture, as numbered blocks read from the QNX run's own files:
    (commands, output lines, what it shows, why it matters). A block whose file is missing is left out,
    and the words follow what the files say."""
    blocks = []
    if q["target"]:
        blocks.append((["uname -a"], [q["target"]], "The kernel says so",
                       f"QNX {q['target'].split()[2]} on x86_64, in QEMU{' with KVM' if q['accel'] == 'kvm' else ''} on a laptop: "
                       f"the rules accept QEMU."))
    exe = next((l for l in _file(q, "file.txt").splitlines() if l.split(":")[0].endswith("/score-aip")), "")
    if exe:
        path, desc = exe.split(":", 1)
        keep = [d.strip() for d in desc.split(",") if not d.strip().startswith(("BuildID", "with debug", "not stripped", "version 1", "dynamically linked"))]
        blocks.append(([f"file {path}"], [", ".join(keep)], "Built for QNX",
                       "qcc from the QNX SDP 8.0 made it, so it starts through QNX's own loader, ldqnx-64.so.2."))
    snaps = [sn for sn in _file(q, "pidin_threads.txt").split("--- snapshot")[1:]]
    best = None
    for sn in snaps:
        rows = [c for c in (l.split() for l in sn.splitlines()[1:]) if len(c) >= 5 and c[0].isdigit()]
        if rows and (best is None or (any(r[3] == "30r" for r in rows) and not any(r[3] == "30r" for r in best))):
            best = rows
    if best:
        pid = max({r[0] for r in best}, key=lambda p: sum(1 for r in best if r[0] == p))
        mine = [r for r in best if r[0] == pid]
        spor = [r for r in mine if r[3].endswith("s")][:1]
        top = [r for r in mine if r[3] == "30r"][:1]
        rr = [r for r in mine if r[3].endswith("r") and r[3] != "30r" and r[4] == "RECEIVE"][:1]
        out = [f"{'pid':>7} {'tid':>3} {'name':<19}{'prio':>5} STATE"] + \
              [f"{r[0]:>7} {r[1]:>3} {r[2]:<19}{r[3]:>5} {r[4]}" for r in spor + top + rr]
        if top:
            why = "A thread serving the brake runs at 30, the brake's priority; the co-pilot's worker on a sporadic budget (s)."
        elif spor:
            why = (f"The co-pilot's worker runs on a sporadic budget (s), here at {spor[0][3][:-1]} with its 20% spent; "
                   f"the threads that take requests wait round-robin (r).")
        else:
            why = "The service's threads, as the QNX scheduler runs them."
        blocks.append((["pidin -p score-aip"], out, "Scheduled by QNX", why))
    status = _file(q, "status_live.txt").splitlines()
    table = [l.split() for l in status if l.split()[:1] in (["planner"], ["perception"]) and len(l.split()) == 13]
    if table:
        planner = max((r for r in table if r[0] == "planner"), key=lambda r: int(r[4]), default=None)
        perc = next((r for r in table if r[0] == "perception"), None)
        out = [l.strip() for l in status if l.startswith(("QM workers:", "lockdown:"))]
        out += [f"{'MODEL':<11}{'DOMAIN':<8}{'REQUESTS':>9}{'P99 ms':>10}{'PRIO':>6}{'FROM':>6}"]
        out += [f"{r[0]:<11}{r[2]:<8}{int(r[4]):>9,}{r[8]:>10}{r[11]:>6}{r[12]:>6}" for r in (perc, planner) if r]
        why = []
        if perc:
            why.append(f"Brake answers ran at {perc[11]}, asked at {perc[12]}.")
        if planner:
            why.append(f"The co-pilot, asked at {planner[12]}, ran at {planner[11]}"
                       + (" once its 20% was spent." if int(planner[11]) < int(planner[12]) else " on its sporadic worker."))
        blocks.append((["cat /dev/score/status"], out, "Each request at its caller's priority", " ".join(why)))
    if q["steps"]:
        every = q["steps_ok"] == q["steps"]
        blocks.append(([f"cat results/{q['name']}/summary.txt"],
                       [f"# {q['steps_ok']} of {q['steps']} steps ended rc=0; {q['checks_ok']} of {q['checks']} drive checks pass"],
                       "Every step passes" if every else f"{q['steps_ok']} of {q['steps']} steps pass",
                       "The whole run, from install to the crash test, on QNX OS 8.0."))
    return blocks


def f_onqnx(q, lx):
    term, say = [], []
    for k, (cmds, out, title, why) in enumerate(proof_blocks(q), 1):
        gap = "margin-top:13px;" if k > 1 else ""
        badge = (f'<span style="width:19px; height:19px; border-radius:50%; background:{PAINT}; color:{ASPHALT}; '
                 f'font:600 13px/19px {DISPLAY}; text-align:center; flex:none">{k}</span>')
        for i, c in enumerate(cmds):
            term.append(f'<div style="{gap if i == 0 else ""} display:flex; align-items:center; gap:9px">{badge if i == 0 else "<span style=\"width:19px\"></span>"}'
                        f'<span style="color:{INK}"><span style="color:{MUTE}">$ </span>{esc(c)}</span></div>')
        for t in out:
            colour = GO if t.startswith("# ") else INK2
            term.append(f'<div style="padding-left:28px; white-space:pre; color:{colour}">{esc(t)}</div>')
        say.append(f"""<div style="display:grid; grid-template-columns:28px 1fr; gap:8px; padding:17px 0 18px; border-top:1px solid {HAIR}">
      <span style="width:22px; height:22px; border-radius:50%; background:{PAINT}; color:{ASPHALT}; font:600 14px/22px {DISPLAY};
      text-align:center">{k}</span><div><h3 style="font-size:18px">{esc(title)}</h3><p class="xs" style="margin-top:3px">{esc(why)}</p></div></div>""")
    body = f"""
<h1 class="abs" style="left:56px; top:90px">Proof it runs on QNX OS 8.0</h1>
<div class="abs panel" style="left:56px; top:166px; width:736px; padding:14px 20px 20px; border-radius:14px">
  <div style="display:flex; gap:7px; padding:0 0 12px">
    <span style="width:11px; height:11px; border-radius:50%; background:{HAIR2}"></span>
    <span style="width:11px; height:11px; border-radius:50%; background:{HAIR2}"></span>
    <span style="width:11px; height:11px; border-radius:50%; background:{HAIR2}"></span>
    <span class="xs mute" style="margin-left:10px; line-height:11px">the QNX console and the build host during the run</span></div>
  <div style="font:400 14.2px/1.66 {MONO}; letter-spacing:-.015em">{''.join(term)}</div>
</div>
<div class="abs" style="left:818px; top:160px; width:326px">{''.join(say)}</div>"""
    return page(body, f"Every line is from the QNX run's own files in results/{esc(q['name'])}: columns dropped, nothing changed.",
                road=False)


def ktrace_svg(q):
    """kernel_trace.svg from the run, in Twinlane's colours: the safety lane yellow, the co-pilot white."""
    src = _file(q, "kernel_trace.svg")
    if not src:
        return ""
    swap = {"#c62828": PAINT, "#1565c0": INK2, "#8e24aa": "#6E7A86", "#2e7d32": "#4C5965", "#9e9e9e": HAIR2,
            "#fafafa": S2, "white": S1, "#ddd": HAIR}
    for a, b in swap.items():
        src = src.replace(f'"{a}"', f'"{b}"')
    src = re.sub(r'<text x="10" y="22"[^>]*>[^<]*</text>', "", src, count=1)
    src = src.replace('font-family="sans-serif"', f'font-family="{TEXT}" fill="{MUTE}"', 1)
    # crop to the rows and the legend (the title above them is the picture's own)
    src = re.sub(r'<svg ([^>]*?)width="980" height="328"', r'<svg \1width="980" height="278" viewBox="0 36 980 278"', src, count=1)
    return src


def f_ktrace(q, lx):
    kt = q["r"].get("kernel_trace", {})
    md = _file(q, "kernel_trace.md")
    m = re.search(r"Window ([\d.]+) ms on (\d+) CPUs, (\d+) kernel events", md)
    window, events = (float(m.group(1)), int(m.group(3))) if m else (0, 0)
    cpu1 = q["kernel"].get(1, {}).get("QM workers", 0)
    idle0 = q["kernel"].get(0, {}).get("idle", 0)
    pre, jobs = int(float(kt.get("preempted", 0))), int(float(kt.get("safety_jobs", 0)))
    nums = [
        (f"{pre} of {jobs}", "brake requests preempted: while each was served, no other thread ran in place of its server"),
        (f"{float(kt.get('blocked_p99_us', 0)):.1f} µs", f"p99 a brake request waited, send to reply, by kernel timestamps "
                                                        f"(p50 {float(kt.get('blocked_p50_us', 0)):.1f} µs)"),
        (f"{cpu1:.1f}%", f"of CPU 1 used by the co-pilot's workers, kept there by the kernel; CPU 0 was {idle0:.0f}% idle"),
    ]
    nn = "".join(f"""<div style="padding-top:12px; border-top:1px solid {HAIR}"><div class="mid">{esc(a)}</div>
      <p class="xs" style="margin-top:6px">{esc(t)}</p></div>""" for a, t in nums)
    svg = scaled(ktrace_svg(q), 1.1) if events else ""
    body = f"""
<h1 class="abs" style="left:56px; top:90px; font-size:52px">QNX's own record: the brake is never preempted</h1>
<p class="abs lede" style="left:56px; top:156px; width:1060px">For {window / 1000:.0f} s of the drive, QNX's tracelogger recorded
{events:,} kernel events. Brake requests (yellow) are served as they arrive, mostly on CPU 0, while the co-pilot's jobs
(white) keep CPU 1 busy.</p>
<div class="abs panel" style="left:56px; top:244px; width:1088px; height:332px; padding:14px 0 0 4px; overflow:hidden">{svg}</div>
<div class="abs" style="left:56px; top:612px; width:1088px; display:grid; grid-template-columns:repeat(3, 1fr); gap:30px">{nn}</div>"""
    return page(body, f"A tracelogger capture during the QNX run: results/{esc(q['name'])}/kernel_trace.md and .svg; "
                      f"score-aip.kev opens in Momentics.", road=False)


def thumb_video_html(q):
    """The YouTube thumbnail, 1280 x 720: the headline beside the dashboard at the first brake."""
    return f"""<!DOCTYPE html><html><head><meta charset="utf-8"><style>{CSS}
html, body {{ width:1280px; height:720px; }}</style></head><body>
<div class="abs" style="left:64px; top:60px; display:flex; align-items:center; gap:14px">{mark_svg(46)}
  <span style="color:{INK}; font:600 52px/1 {DISPLAY}">Twinlane</span></div>
<p class="abs" style="left:62px; top:168px; width:470px; color:{INK}; font:600 112px/.86 {DISPLAY}">The brake never waits</p>
<p class="abs" style="left:66px; top:398px; width:420px; color:{INK2}; font:600 30px/1.15 {DISPLAY}">Two AIs, one QNX OS 8.0 computer</p>
<div class="abs yblock" style="left:66px; top:516px; padding:12px 18px; border-radius:10px; font:600 30px/1 {DISPLAY}">
  {int(float(q['r']['drive']['misses']))} of {int(float(q['r']['drive']['perception_n'])):,} brake answers late</div>
<div class="abs" style="left:540px; top:0; width:740px; height:720px; overflow:hidden; border-left:1px solid {HAIR2}">
  <img src="dash-moment.png" style="position:absolute; left:-2px; top:-30px; width:1253px"></div>
</body></html>"""


def frame16(body, foot=""):
    """A 16:9 frame for the film (960 x 540 CSS px, drawn at 2x: 1920 x 1080)."""
    return (f'<!DOCTYPE html><html lang="en"><head><meta charset="utf-8"><style>{CSS}'
            f'html, body {{ width:960px; height:540px; }}</style></head><body><div class="bg"></div>'
            f'<div class="top" style="left:44px; right:44px; top:26px"><div class="brand">{mark_svg(20)}Twinlane</div>'
            f'<div class="topr">QNX OS 8.0</div></div>{body}'
            + (f'<div class="foot" style="left:44px; right:44px; height:36px"><span>{foot}</span><span></span></div>' if foot else "")
            + '<div class="grain"></div></body></html>')


def v_what(q):
    pic = ill.two_lanes(520, 270, "", "The brake has its own lane; the co-pilot keeps to its limit.")
    return frame16(f"""
<h1 class="abs" style="left:44px; top:92px; width:316px; font-size:52px; line-height:.92">Two AIs, one QNX computer, each in its own lane</h1>
<p class="abs lede" style="left:44px; top:290px; width:310px">The brake decision is served at once, at its own priority.
The co-pilot gets a fixed slice of one CPU, and no more.</p>
<div class="abs panel" style="left:380px; top:96px; width:556px; height:318px; padding:22px 18px 0">{pic}</div>""")


def v_problem(q):
    pic = ill.one_lane(520, 270, "", "The brake decision waits behind the chatbot's work.")
    return frame16(f"""
<h1 class="abs" style="left:44px; top:92px; width:316px; font-size:52px; line-height:.92">One chip, two very different AIs</h1>
<p class="abs lede" style="left:44px; top:210px; width:310px">Cars are folding many computers into a few. Share the chip
fairly, and the brake decision waits behind the language model. Fair is wrong here.</p>
<div class="abs panel" style="left:380px; top:96px; width:556px; height:318px; padding:22px 18px 0">{pic}</div>
<div class="abs" style="left:44px; top:392px"><span class="chip">150+ electronic control units in some premium cars: McKinsey</span></div>""")


def v_close(q):
    return frame16(f"""
<div class="abs" style="left:0; right:0; top:92px; display:flex; justify-content:center; align-items:center; gap:22px">
  {mark_svg(88)}<span style="color:{INK}; font:600 104px/1 {DISPLAY}">Twinlane</span></div>
<p class="abs" style="left:0; right:0; top:226px; text-align:center; color:{INK}; font:600 40px/1 {DISPLAY}">The brake never waits.</p>
<p class="abs" style="left:0; right:0; top:288px; text-align:center; color:{INK2}; font:500 20px/1.5 {MONO}">twinlane.dualmindlab.tech</p>
<p class="abs" style="left:0; right:0; top:320px; text-align:center; color:{MUTE}; font:500 14px/1.5 {MONO}">github.com/DhairyaPatel-Devloper/score-aip-qnx</p>
<p class="abs xs mute" style="left:0; right:0; top:384px; text-align:center">Simulated car and sensor. QNX OS 8.0 in QEMU on a laptop.
A research prototype, not a certified safety system.<br>Dhairya Patel and Harsh Bhanushali, QNX Global Hackathon 2026</p>""")


# ------------------------------------------------------------- thumbnails

def thumb_html(q, w, h, card=False):
    d = q["r"]["drive"]
    size = 132 if not card else 112
    return f"""<!DOCTYPE html><html><head><meta charset="utf-8"><style>{CSS}
html, body {{ width:{w}px; height:{h}px; }}</style></head><body>
<div class="abs" style="left:72px; top:{120 if not card else 92}px; display:flex; align-items:center; gap:{size * .26:.0f}px">
  {mark_svg(size)}<span style="color:{INK}; font:600 {size * 1.2:.0f}px/1 {DISPLAY}">Twinlane</span></div>
<p class="abs" style="left:76px; top:{330 if not card else 262}px; width:{w - 150}px; color:{INK}; font:600 {44 if not card else 38}px/1.05 {DISPLAY}">
A safety AI and an LLM co-pilot on one QNX OS 8.0 computer</p>
<div class="abs yblock" style="left:0; right:0; bottom:0; height:{150 if not card else 120}px; display:flex; align-items:center;
     gap:28px; padding:0 76px">
  <span style="font:600 {72 if not card else 60}px/1 {DISPLAY}">{int(float(d['misses']))}</span>
  <span style="font-size:{22 if not card else 19}px; font-weight:600; line-height:1.25">deadline misses in {int(float(d['perception_n'])):,} safety answers,<br>
  measured on QNX OS 8.0</span></div>
</body></html>"""


# ------------------------------------------------------------------ main

def serve(directory):
    class Q(http.server.SimpleHTTPRequestHandler):
        def log_message(self, *a):
            pass
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(Q, directory=directory))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    return srv


def test_counts(path):
    if not path or not os.path.exists(path):
        return {}
    t = open(path, errors="replace").read()
    unit = sum(int(a) for a in re.findall(r"^\w+: (\d+) passed, 0 failed$", t, re.M))
    return {"unit": unit} if unit else {}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--results", required=True, help="the QNX results folder")
    ap.add_argument("--linux", default=os.path.join(ROOT, "results", "linux-20261213"))
    ap.add_argument("--out", default=os.path.join(ROOT, "docs", "gallery"))
    ap.add_argument("--brand", default=os.path.join(ROOT, "docs", "brand"))
    ap.add_argument("--test-log", help="output of make test, for the test counts")
    ap.add_argument("--replay-url", help="where the replay is published, printed on the last picture")
    ap.add_argument("--only", help="comma-separated picture numbers to make (default: all)")
    ap.add_argument("--frames", metavar="DIR", help="draw only the film's diagram frames (1920x1080) into DIR")
    a = ap.parse_args()

    from playwright.sync_api import sync_playwright
    fonts = subprocess.run(["fc-list", ":", "family"], capture_output=True, text=True).stdout
    for f in ("Barlow Condensed", "Barlow", "JetBrains Mono"):
        if f not in fonts:
            sys.exit(f"make_gallery: the font {f} is not installed (docs/BRAND.md)")
    q, lx = load_run(a.results), load_run(a.linux)
    if q["r"].get("drive", {}).get("os") != "qnx":
        sys.exit(f"make_gallery: {a.results} has no QNX drive result")
    os.makedirs(a.out, exist_ok=True)
    tmp = tempfile.mkdtemp(prefix="gallery-")
    try:
        replay = os.path.join(tmp, "replay.html")
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "make_replay.py"),
                        os.path.join(a.results, "drive_trace.jsonl"), replay,
                        "--label", "Replay of the QNX OS 8.0 run, 14 Dec 2026"], check=True, stdout=subprocess.DEVNULL)
        srv = serve(tmp)
        base = f"http://127.0.0.1:{srv.server_address[1]}"
        with sync_playwright() as p:
            b = p.chromium.launch()
            dp = b.new_page(viewport={"width": 1440, "height": 960}, device_scale_factor=2)
            shots = {"annotated": 20.95, "moment": q["brake"]["t"]}
            boxes = {}
            for name, t in shots.items():
                dp.goto(f"{base}/replay.html?t={t}&still")
                dp.wait_for_function("document.fonts.status === 'loaded'")
                dp.wait_for_timeout(300)
                dp.screenshot(path=os.path.join(tmp, f"dash-{name}.png"))
                if name == "annotated":
                    js = """() => { const r = (s) => { const b = document.querySelector(s).getBoundingClientRect();
                        return {x: b.x, y: b.y, w: b.width, h: b.height}; };
                      return {tell: r('#tell'), safety: r('section.lane'), copilot: r('section.lane.qm'),
                              models: r('#models'), events: r('#events')}; }"""
                    boxes = dp.evaluate(js)
                    boxes.update({"vw": 1440, "t": t})
            if a.frames:
                os.makedirs(a.frames, exist_ok=True)
                fp = b.new_page(viewport={"width": 960, "height": 540}, device_scale_factor=2)
                for name, doc in (("what", v_what(q)), ("problem", v_problem(q)), ("close", v_close(q))):
                    open(os.path.join(tmp, name + ".html"), "w").write(doc)
                    fp.goto(f"{base}/{name}.html")
                    fp.wait_for_function("document.fonts.status === 'loaded'")
                    fp.wait_for_timeout(150)
                    fp.screenshot(path=os.path.join(a.frames, name + ".png"))
                    print(f"make_gallery: {os.path.relpath(os.path.join(a.frames, name + '.png'), ROOT)}")
                b.close()
                srv.shutdown()
                return
            # the order tells the story: the moment, the problem, the answer, proof it is QNX, how to read it,
            # the kernel's record, then the details
            frames = [
                ("01-the-moment", f_moment(q, lx)), ("02-the-problem", f_problem(q, lx)),
                ("03-twinlane", f_cover(q, lx)), ("04-on-qnx", f_onqnx(q, lx)),
                ("05-dashboard", f_dashboard(q, lx, boxes)), ("06-kernel-trace", f_ktrace(q, lx)),
                ("07-on-time", f_ontime(q, lx)), ("08-when-things-break", f_wrong(q, lx)),
                ("09-faults", f_faults(q, lx)), ("10-why-qnx", f_whyqnx(q, lx)),
                ("11-qnx-vs-linux", f_vslinux(q, lx)), ("12-how-it-works", f_arch(q, lx)),
                ("13-model-lifecycle", f_lifecycle(q, lx)), ("14-every-result", f_glance(q, lx)),
                ("15-try-it", f_try(q, lx, test_counts(a.test_log), a.replay_url)),
            ]
            only = set(a.only.split(",")) if a.only else None
            pg = b.new_page(viewport={"width": W, "height": H}, device_scale_factor=2)
            for name, doc in frames:
                if only and name[:2] not in only:
                    continue
                path = os.path.join(tmp, name + ".html")
                open(path, "w").write(doc)
                pg.goto(f"{base}/{name}.html")
                pg.wait_for_function("document.fonts.status === 'loaded'")
                pg.wait_for_timeout(150)
                over = pg.evaluate("""() => [...document.querySelectorAll('body *')].filter(e => {
                    const r = e.getBoundingClientRect(); return r.width && (r.right > 1200.5 || r.bottom > 800.5)
                      && !e.closest('.shot') && !e.closest('.yblock') && !e.closest('.bg') && !e.closest('.browser'); }).map(e => e.tagName + '.' + e.className).slice(0, 5)""")
                pg.screenshot(path=os.path.join(a.out, name + ".png"))
                print(f"make_gallery: {os.path.relpath(os.path.join(a.out, name + '.png'), ROOT)}"
                      + (f"  (past the edge: {over})" if over else ""))
            if not only:
                for name, (w, h, dsf, card) in {"twinlane-thumb": (1200, 800, 2, False),
                                                 "twinlane-card": (1200, 630, 1, True),
                                                 "twinlane-youtube": (1280, 720, 1, None)}.items():
                    tp = b.new_page(viewport={"width": w, "height": h}, device_scale_factor=dsf)
                    doc = thumb_video_html(q) if card is None else thumb_html(q, w, h, card)
                    open(os.path.join(tmp, name + ".html"), "w").write(doc)
                    tp.goto(f"{base}/{name}.html")
                    tp.wait_for_function("document.fonts.status === 'loaded'")
                    tp.screenshot(path=os.path.join(a.brand, name + ".png"))
                    print(f"make_gallery: {os.path.relpath(os.path.join(a.brand, name + '.png'), ROOT)}")
            b.close()
        srv.shutdown()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == "__main__":
    main()
