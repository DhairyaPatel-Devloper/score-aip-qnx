#!/usr/bin/env python3
"""Compare recorded runs side by side: the Linux reference and a QNX run.

  compare_results.py results/linux-20261213 results/qnx-<stamp> [--write docs/RESULTS.md]

Reads each directory's results.txt (RESULT lines), plus, when present,
priority.txt, status_file.txt and check_drive.txt from a QNX run, and prints
one Markdown table. With --write, the table replaces the block between
<!-- compare:start --> and <!-- compare:end --> in the given file.

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os
import re
import sys


def results(d):
    """Parse RESULT lines; the first line of each kind is the reference."""
    out = {}
    path = os.path.join(d, "results.txt")
    if not os.path.exists(path):
        return out
    for line in open(path):
        if not line.startswith("RESULT "):
            continue
        kv = dict(p.split("=", 1) for p in line.split()[1:] if "=" in p)
        if kv.get("demo") == "drive":
            kind = "drive"
        elif kv.get("demo") == "budget":
            kind = "budget"
        elif kv.get("demo") == "restart":
            kind = "restart"
        elif kv.get("demo") == "safety_gate":
            kind = "safety_gate"
        elif kv.get("demo") == "kernel_trace":
            kind = "kernel_trace"
        elif kv.get("demo") == "death":
            kind = "death"
        elif kv.get("demo") == "odd":
            kind = "odd"
        elif "planners" in kv:
            kind = "mixed" if kv["planners"] != "0" else "mixed_idle"
        else:
            continue
        # the first line of a kind is the reference; later lines only add
        # fields it does not have (a newer release measuring something more)
        ref = out.setdefault(kind, {})
        for k, v in kv.items():
            ref.setdefault(k, v)
    return out


def text(d, name):
    p = os.path.join(d, name)
    return open(p, errors="replace").read() if os.path.exists(p) else ""


def ms(us):
    v = float(us) / 1000.0
    return f"{v:.3f}" if v < 10 else f"{v:.1f}"


def served(d, r):
    """Priority perception requests ran at inside the service, from the drive
    trace, plus demo_priority's two clients when a run recorded them."""
    parts = []
    trace = os.path.join(d, "drive_trace.jsonl")
    if os.path.exists(trace):
        last = None
        for line in open(trace):
            if line.startswith("{"):
                p = json.loads(line).get("perc", {})
                if p.get("served_prio", -1) >= 0:
                    last = p
        if last:
            parts.append(f"{last['served_prio']} for a priority-{last['prio']} client")
    m = re.search(r"slow request ran at priority (-?\d+), urgent at (-?\d+)", text(d, "priority.txt"))
    if m:
        parts.append(f"`demo_priority`: {m.group(2)} for 30, {m.group(1)} for 10")
    return "; ".join(parts) or None


def check(d):
    t = text(d, "check_drive.txt")
    if not t:
        return None
    ok, bad = t.count("[PASS]"), t.count("[FAIL]")
    return f"{ok} pass, {bad} fail"


def table(dirs):
    rows = []
    cols = [results(d) for d in dirs]

    def row(label, fn):
        cells = []
        for d, r in zip(dirs, cols):
            try:
                v = fn(d, r)
            except (KeyError, ValueError):
                v = None
            cells.append(v if v else "not recorded")
        rows.append(f"| {label} | " + " | ".join(cells) + " |")

    def mixed(kind):
        return lambda d, r: (f"{ms(r[kind]['p50_us'])} / {ms(r[kind]['p99_us'])} / {ms(r[kind]['max_us'])} ms, "
                             f"{r[kind]['misses']} misses")

    row("Perception p50 / p99 / worst, 2 LLM clients (`demo_mixed`, 50 Hz, 10 ms deadline)", mixed("mixed"))
    row("The same with no LLM load", mixed("mixed_idle"))
    row("Drive scenario: p50 / p99 / worst, misses", mixed("drive"))
    row("Drive scenario: 20 ms tick wake-up lateness p99 / worst",
        lambda d, r: f"{ms(r['drive']['jitter_p99_us'])} / {ms(r['drive']['jitter_max_us'])} ms")
    row("Drive scenario: collisions, plans (full / partial / timeout)",
        lambda d, r: (f"{r['drive']['collisions']}, {r['drive']['plans']} "
                      f"({r['drive']['full']} / {r['drive']['partial']} / {r['drive']['timeout']})"))
    row("Median answer: time in the model / trip through the service (IPC, checks, copies)",
        lambda d, r: f"{ms(r['drive']['model_p50_us'])} / {ms(r['drive']['ipc_p50_us'])} ms")
    row("Priority a request ran at inside the service", served)
    row("LLM CPU share, alone / with a priority-5 hog on every CPU (`demo_budget`)",
        lambda d, r: (f"{float(r['budget']['free_pct']):.0f}% / {float(r['budget']['hogs_pct']):.0f}% of a core"
                      + (f" (budget {float(r['budget']['budget_pct']):.0f}%)"
                         if float(r['budget']['budget_pct']) > 0 else " (no budget)")))
    row("Crash recovery: SIGKILL the service, time until perception answers again",
        lambda d, r: "; ".join(x for x in [
            (f"drive: {float(r['drive']['outage_ms']):.0f} ms, {r['drive']['unavail']} fail-safe frame(s)"
             if int(r.get('drive', {}).get('restarts', 0)) > 0 else None),
            (f"`demo_restart`: {float(r['restart']['outage_ms']):.0f} ms" if 'restart' in r else None)] if x))
    row("Hang recovery: SIGSTOP the service, time until perception answers again (heartbeat, 500 ms limit)",
        lambda d, r: (f"{float(r['restart']['hang_ms']):.0f} ms"
                      + ("; black box: hung, no heartbeat" if r['restart'].get('hang_blackbox') == '1' else "")
                      if float(r['restart'].get('hang_ms', -1)) > 0 else None))
    row("Death notice: SIGKILL the service between two 20 ms ticks, time until the loop knows "
        "(QNX: _PULSE_CODE_COIDDEATH; Linux: POLLHUP)",
        lambda d, r: (f"{float(r['death']['notice_ms']):.3f} ms; answers again after {float(r['death']['back_ms']):.0f} ms"
                      if float(r['death'].get('notice_ms', -1)) >= 0 else None))
    row("Drive with the operating-domain monitor (0.6.0 on): answers flagged outside perception's "
        "trained domain, frames the lane rule held",
        lambda d, r: (f"{r['drive']['dom_frames']} flagged, {r['drive']['dom_held']} held"
                      if 'dom_frames' in r.get('drive', {}) else None))
    row("Drive with perception 1.1.0 in shadow (0.6.18 on): scans compared before the crash test, agreement, "
        "dropped, the shadow's run time p99",
        lambda d, r: (f"{int(r['drive']['shadow_n']):,} compared, "
                      f"{100.0 * float(r['drive']['shadow_agree']) / float(r['drive']['shadow_n']):.1f}% agree, "
                      f"{r['drive']['shadow_dropped']} dropped, p99 {r['drive']['shadow_p99_us']} us"
                      if int(r.get('drive', {}).get('shadow_n', 0)) > 0 else None))
    row("Operating-domain monitor (`demo_odd`): the service's verdict matches the offline one; "
        "wrong answers flagged; out-of-domain request refused",
        lambda d, r: (f"{r['odd']['agree']}/{r['odd']['scans']} match; {r['odd']['wrong_flagged']} of "
                      f"{r['odd']['wrong']} wrong answers flagged; refused {r['odd']['refused']}"
                      + (f"; perception 1.1.0 installed, the creeping scan inside its domain"
                         f"{' and answered right' if r['odd'].get('right_1_1') == '1' else ''}, rolled back"
                         if r['odd'].get('upgrade') == '1' and r['odd'].get('inside_1_1') == '1'
                         and r['odd'].get('rolled_back') == '1' else "")
                      if 'agree' in r.get('odd', {}) else None))
    row("Black box after the crash: names the dead service and the request in flight",
        lambda d, r: ("yes: killed by signal 9, planner in flight"
                      if r['restart'].get('blackbox') == '1' and r['restart'].get('inflight_planner') == '1'
                      else "dead service named" if r['restart'].get('blackbox') == '1' else "no report"))
    row("Safety lane: trusted client / untrusted client on the safety model, untrusted on the QM planner",
        lambda d, r: (("opens" if r['safety_gate'].get('brake_safety') == '1' else "refused") + " / "
                      + ("refused" if r['safety_gate'].get('info_safety') == '0' else "OPENS (gate failed)") + ", "
                      + ("planner opens" if r['safety_gate'].get('info_qm') == '1' else "planner refused")
                      + (", locked ability not retaken" if r['safety_gate'].get('retake_safety') == '0' else "")
                      + (" (kernel-checked ability)" if r['safety_gate'].get('os') == 'qnx' else " (group rule)")))
    row("Kernel trace (QNX tracelogger): perception requests preempted / client blocked p50, p99 / "
        "CPUs the LLM workers ran on",
        lambda d, r: (f"{r['kernel_trace']['preempted']} of {r['kernel_trace']['safety_jobs']} preempted, "
                      f"blocked {r['kernel_trace']['blocked_p50_us']} / {r['kernel_trace']['blocked_p99_us']} us, "
                      f"LLM on CPU {r['kernel_trace']['qm_cpus']}"))
    row("Drive trace checks (`check_drive.txt`)", lambda d, r: check(d))
    head = "| | " + " | ".join(label_of(d, c) for d, c in zip(dirs, cols)) + " |"
    sep = "|---|" + "---|" * len(dirs)
    return "\n".join([head, sep] + rows)


def label_of(d, r):
    any_kv = next(iter(r.values()), {})
    os_name = any_kv.get("os", "?")
    name = {"qnx": "QNX OS 8.0", "linux": "Linux"}.get(os_name, os_name)
    return f"{name} (`{os.path.basename(os.path.normpath(d))}`)"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dirs", nargs="+")
    ap.add_argument("--write")
    a = ap.parse_args()
    # A mistyped directory must not pass for an empty run: with --write it
    # would replace the measured table with "not recorded" everywhere.
    for d in a.dirs:
        if not os.path.isdir(d):
            print("compare_results: no such directory: %s" % d, file=sys.stderr)
            return 2
        if not os.path.exists(os.path.join(d, "results.txt")):
            print("compare_results: no results.txt in %s: is it a run's directory?" % d, file=sys.stderr)
            if a.write:
                print("compare_results: %s not written" % a.write, file=sys.stderr)
                return 2
    t = table(a.dirs)
    if not a.write:
        print(t)
        return 0
    s = open(a.write).read()
    start, end = "<!-- compare:start -->", "<!-- compare:end -->"
    if start not in s or end not in s:
        sys.exit(f"{a.write}: no {start} ... {end} block")
    s = s[: s.index(start) + len(start)] + "\n" + t + "\n" + s[s.index(end):]
    open(a.write, "w").write(s)
    print(f"updated {a.write}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
