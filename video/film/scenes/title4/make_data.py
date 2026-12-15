#!/usr/bin/env python3
"""The title's chart data, straight from our QNX run: every sampled brake answer of the 42 s drive (time,
latency, running count), the co-pilot's running request count, the crash and the restart.
  python3 scenes/title4/make_data.py [results/qnx-20261214-2025]   -> scenes/title4/data.js"""
import json, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__))
cands = [sys.argv[1]] if len(sys.argv) > 1 else [os.path.join(HERE, "..", "..", "..", "..", "results", "qnx-20261214-2025"),
                                                  "/home/claude/score-aip-qnx/results/qnx-20261214-2025"]
R = next(p for p in cands if os.path.exists(os.path.join(p, "drive_trace.jsonl")))
rows, res = [], {}
for line in open(os.path.join(R, "drive_trace.jsonl")):
    if line.startswith("{"): rows.append(json.loads(line))
    elif line.startswith("RESULT"): res = dict(kv.split("=", 1) for kv in line.split()[1:])
ev = {e["text"]: e["t"] for r in rows for e in r.get("events", [])}
crash = next(t for txt, t in ev.items() if txt.startswith("crash test"))
back = next(txt for txt in ev if txt.startswith("service back after"))
D = {"samples": [[r["t"], r["perc"]["last_us"], r["perc"]["n"], r["load"].get("reqs", 0) if isinstance(r.get("load"), dict) else 0] for r in rows],
     "n": int(res["perception_n"]), "misses": int(res["misses"]), "max_us": float(res["max_us"]), "p99_us": float(res["p99_us"]),
     "deadline_ms": rows[0]["perc"]["deadline_ms"], "seconds": float(res["seconds"]), "assistant_reqs": int(res["assistant_reqs"]),
     "crash_t": crash, "outage_ms": float(res["outage_ms"]), "failsafe_frames": int(re.search(r"(\d+) frames ran the fail-safe", back).group(1)),
     "plan_text": rows[0]["plan"]["text"]}
open(os.path.join(HERE, "data.js"), "w").write("window.DRIVE = " + json.dumps(D, separators=(",", ":")) + ";\n")
print("data.js:", len(D["samples"]), "samples, n", D["n"], "crash at", crash, "outage", D["outage_ms"], "ms, fail-safe frames", D["failsafe_frames"], "plan:", D["plan_text"])
