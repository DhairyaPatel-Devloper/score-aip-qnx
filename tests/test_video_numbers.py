#!/usr/bin/env python3
"""tools/video_numbers.py: numbers come from the run, and a scene the run
does not support is marked for a rewrite instead of being said.

SPDX-License-Identifier: Apache-2.0
"""
import os
import shutil
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import video_numbers  # noqa: E402

fails = 0


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    fails += 0 if cond else 1


DRIVE = ("RESULT tag=qnx-qemu os=qnx demo=drive seconds=42.0 perception_n=2100 p50_us=40.0 p99_us=95.0 "
         "max_us=310.0 misses={misses} collisions=0 plans=42 full=40 partial=2 timeout=0 restarts=1 outage_ms=12.4 "
         "shadow_n=1850 shadow_agree=1628 shadow_differ=222 shadow_dropped=0 shadow_p99_us=40\n")
BUDGET = "RESULT tag=qnx-qemu os=qnx demo=budget cpus=2 planners=1 budget_pct=20.0 free_pct=99.0 hogs_pct=19.6\n"
TRACE = "RESULT tag=qnx-qemu os=qnx demo=kernel_trace safety_jobs=100 preempted=0 blocked_p50_us=9 blocked_p99_us=31 qm_cpus=1\n"


def run(misses):
    d = tempfile.mkdtemp(dir=os.path.join(ROOT, "results"), prefix="qnx-test-")
    try:
        with open(os.path.join(d, "results.txt"), "w") as f:
            f.write(DRIVE.format(misses=misses) + BUDGET + TRACE)
        with open(os.path.join(d, "priority.txt"), "w") as f:
            f.write("slow request ran at priority 10, urgent at 30\n")
        with open(os.path.join(d, "drive_trace.jsonl"), "w") as f:
            f.write('{"t": 0.02, "v": 16.5, "obst": 60.0, "cls": "CLEAR", "load": {"qm_cpu_pct": 40.0}}\n')
            f.write('{"t": 2.52, "v": 17.08, "obst": 31.3, "cls": "BRAKE", "load": {"qm_cpu_pct": 99.2}}\n')
            f.write('{"t": 2.54, "v": 16.9, "obst": 30.9, "cls": "BRAKE", "load": {"qm_cpu_pct": 98.0}}\n')
        with open(os.path.join(d, "summary.txt"), "w") as f:
            f.write("status rc=0\ndrive rc=0\nsecpol rc=1\n")
        for name in ("admission.txt", "kernel_trace.md", "safety_gate.txt", "budget.txt"):
            open(os.path.join(d, name), "w").close()
        return video_numbers.render(os.path.relpath(d, ROOT))
    finally:
        shutil.rmtree(d)


text, warn = run(0)
check("2,100 brake decisions" in text, "the drive's numbers come from the run (2,100 decisions)")
check("served at 30, its own priority" in text, "the served priority comes from priority.txt")
check("0 of 100 brake requests preempted" in text, "the kernel trace's numbers come from the run")
check("it still gets 20 percent" in text, "the co-pilot's share beside the hogs comes from the budget line")
check("agreed on 88 percent of 1,850 scans" in text, "the shadow's agreement comes from the drive line")
check("At 61 kilometres an hour, a pedestrian steps out 31 metres ahead." in text,
      "the hook's moment is the first BRAKE frame of the drive (61 km/h, 31 m)")
check("using 99 percent of its CPU" in text and "1.8 s" in text,
      "the co-pilot's load and the time left come from that frame (99%, 1.8 s)")
check("2 of 3 test steps pass" in text, "the steps come from summary.txt (2 of 3)")
check("The same code on Linux: 0." in text and "On Linux, 8." in text,
      "the Linux comparison comes from the Linux reference run (priority 0, 8%)")
check("0:00 A real moment" in text and "seconds; YouTube needs" not in " ".join(warn),
      "the YouTube chapters start at 0:00 and each lasts 10 s or more")
check("Rewrite before recording" not in text and not warn, "a QNX run that shows everything: no rewrite, no warning")
check("<from the QNX run>" not in text, "no number is left empty")
check("(not in this results folder)" not in text, "every source file the scenes name is in the run's folder")
import json as _json, os as _os
_ids = [sc["id"] for sc in _json.load(open(_os.path.join(video_numbers.ROOT, "video", "script.json")))["scenes"]]
_framed = [str(k) for k, i in enumerate(_ids, 1) if _os.path.exists(_os.path.join(video_numbers.ROOT, "video", "frames", i + ".png"))]
_want = ", ".join(_framed[:-1]) + " and " + _framed[-1]
check(f"diagram frames for scenes {_want} are in" in text,
      f"the scenes with a diagram frame are counted from video/frames ({_want})")

text, warn = run(3)
check("Rewrite before recording" in text and any("misses == 0" in w for w in warn),
      "3 missed deadlines: the drive scene is marked for a rewrite, not said")

text, warn = video_numbers.render(video_numbers.LINUX_REF)
check(any("needs a QNX run" in w for w in warn), "the Linux reference: the kernel trace scene needs a QNX run")
check(any("sporadic budget" in w for w in warn), "the Linux reference: the allowance scene needs a sporadic budget")

total = text.split("\n")[2]
check(total.startswith("# Demo video storyboard (") and total < "# Demo video storyboard (3:00)",
      f"the narration fits in three minutes ({total[25:-1]})")
print(f"test_video_numbers: {'PASS' if fails == 0 else 'FAIL'}")
sys.exit(1 if fails else 0)
