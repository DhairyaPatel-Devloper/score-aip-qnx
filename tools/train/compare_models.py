#!/usr/bin/env python3
"""Compare two perception versions on the same scans, condition by condition.

Both models answer exactly the same 5,000 generated scans per condition
(perception_data.py, fixed seeds). Writes compare-<old>.json next to the
new model's weights and prints the table the changelog quotes.

Usage: tools/train/compare_models.py [--old models/src/perception-1.0.0] [--new models/src/perception-1.1.0]

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import perception_data as pdata  # noqa: E402
from fit_monitor import forward, load_aipw  # noqa: E402

CONDITIONS = [  # name, seed, generator conditions
    ("normal speeds, 3-35 m/s", 1007, {"speed_range": (3.0, 35.0)}),
    ("creeping, 0.5-2.5 m/s", 7302, {"speed_range": (0.5, 2.5)}),
    ("standing still, 0 m/s", 7303, {"speed_range": (0.0, 0.0)}),
]


def scores(model, X, y):
    p = forward(model, X).argmax(1)
    brake = y == 2
    return {"right": round(float((p == y).mean()) * 100, 1),
            "missed_brake": round(float((brake & (p < 2)).sum() / max(brake.sum(), 1)) * 100, 1),
            "false_brake": round(float(((y < 2) & (p == 2)).mean()) * 100, 1)}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--old", default="models/src/perception-1.0.0")
    ap.add_argument("--new", default="models/src/perception-1.1.0")
    ap.add_argument("-n", type=int, default=5000)
    a = ap.parse_args()
    old_v, new_v = os.path.basename(a.old).split("-")[-1], os.path.basename(a.new).split("-")[-1]
    old, new = load_aipw(os.path.join(a.old, "perception.aipw")), load_aipw(os.path.join(a.new, "perception.aipw"))
    rows = []
    for name, seed, cond in CONDITIONS:
        X, y = pdata.dataset(a.n, seed, **cond)
        rows.append({"condition": name, "n": a.n, "brake_share": round(float((y == 2).mean()) * 100, 1),
                     old_v: scores(old, X, y), new_v: scores(new, X, y)})
    print(f"{'condition':26s} {'BRAKE':>6s} | {old_v + ' right':>12s} {'missed brake':>12s} | "
          f"{new_v + ' right':>12s} {'missed brake':>12s}")
    for r in rows:
        print(f"{r['condition']:26s} {r['brake_share']:5.1f}% | {r[old_v]['right']:11.1f}% {r[old_v]['missed_brake']:11.1f}% | "
              f"{r[new_v]['right']:11.1f}% {r[new_v]['missed_brake']:11.1f}%")
    out = os.path.join(a.new, f"compare-{old_v}.json")
    with open(out, "w") as f:
        json.dump({"old": old_v, "new": new_v, "same_scans_per_condition": a.n, "conditions": rows,
                   "notes": "percentages of the scans in each condition; missed brake is of the scans labelled BRAKE"},
                  f, indent=2)
    print(f"wrote {out}")


if __name__ == "__main__":
    main()
