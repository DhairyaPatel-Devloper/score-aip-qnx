#!/usr/bin/env python3
"""Check a demo_drive JSON trace: every scripted decision happened.

  check_drive.py trace.jsonl [--strict-rt]

Fails unless: three forged packages were refused (identity conflict, hash
mismatch, untrusted signature), the signed upgrade activated, the injected
health failure rolled back, the blinded sensor was classified SENSOR_FAULT,
no collision, plans were produced, and (with --strict-rt) no perception
deadline was missed. A drive with a shadow (demo_drive -S) must have
compared scans before the crash test, and the frames must carry its
live numbers for the dashboard; how many it dropped is reported. Traces that carry them also need the priority each
request ran at inside the service and the planner's CPU time; on QNX, with
real-time priorities granted, perception must have run at its client's
priority (message-driven priority inheritance).

SPDX-License-Identifier: Apache-2.0
"""
import json
import sys


LANE_RULE_M = 20.0   # demo_drive: an out-of-domain CLEAR needs the lane clear this far


def main(path: str, strict: bool, monitor: bool = False) -> int:
    frames = [json.loads(l) for l in open(path) if l.startswith("{")]
    result = next((l for l in open(path) if l.startswith("RESULT")), "")
    events = {}
    for f in frames:
        for e in f["events"]:
            events[(e["t"], e["text"])] = e
    kinds = [e["kind"] for e in events.values()]
    texts = " | ".join(e["text"] for e in events.values())
    last = frames[-1] if frames else {}
    checks = [
        ("frames recorded", len(frames) > 100),
        ("forged identity refused", "IDENTITY_CONFLICT" in texts),
        ("edited model refused", "HASH_MISMATCH" in texts),
        ("unknown signer refused", "SIGNATURE_INVALID" in texts),
        ("nothing hostile accepted", "breach" not in kinds),
        ("signed upgrade activated", kinds.count("upgrade") >= 1),
        ("rollback to last-known-good", kinds.count("rollback") >= 1),
        ("sensor fault detected", any(f["cls"] == "SENSOR_FAULT" for f in frames)),
        ("no collision", last.get("collisions", 1) == 0),
        ("plans produced", last.get("plan", {}).get("n", 0) > 0),
    ]
    perc = last.get("perc", {})
    if "served_prio" in perc:
        served = [f["perc"] for f in frames if f["perc"].get("served_prio", -1) >= 0]
        checks.append(("service reported the priority it ran at", bool(served)))
        if last.get("os") == "qnx" and perc.get("rt"):
            checks.append(("perception ran at its client's priority (QNX inheritance)",
                           bool(served) and all(p["served_prio"] == p.get("prio") for p in served)))
    crash = [e for e in events.values() if e["text"].startswith("crash test: score-aip")]
    if crash:
        back = [e for e in events.values() if e["text"].startswith("service back after")]
        checks.append(("perception came back after the crash test (supervised restart)", bool(back)))
        bb = [e for e in events.values() if e["text"].startswith("black box: pid")]
        if bb or "version" in last.get("svc", {}):      # traces from 0.3.0 on have the black box
            checks.append(("the new service's black box reported the crash (killed by signal 9)",
                           any("killed by signal 9" in e["text"] for e in bb)))
    if "cpu_ms" in last.get("plan", {}):
        # the last plan may have expired in the queue, so look across the run
        checks.append(("planner CPU time measured", any(f["plan"].get("cpu_ms", 0) > 0 for f in frames)))
    if " shadow_n=" in result:     # 0.6.18 on: demo_drive -S, a perception version in shadow
        kv = dict(p.split("=", 1) for p in result.split()[1:] if "=" in p)
        n, dropped = int(kv.get("shadow_n", 0)), int(kv.get("shadow_dropped", 0))
        # Dropped copies are allowed by design (the brake loop never waits for the
        # shadow); how many a slow target drops is reported, not judged.
        checks.append((f"the shadow compared scans before the crash test ({n} compared, {dropped} dropped)", n > 0))
        checks.append(("the shadow's report reached the timeline",
                       any(e["kind"] == "shadow" and "agreed" in e["text"] for e in events.values())))
        live = [f["shadow"] for f in frames if f.get("shadow") and f["shadow"].get("live")]
        checks.append((f"the dashboard showed the shadow live ({len(live)} frames with its numbers)",
                       bool(live) and all(0 <= x["agree"] <= x["n"] for x in live)
                       and live[-1]["n"] >= live[0]["n"] and live[-1]["ver"] != live[-1]["against"]))
    if strict:
        checks.append(("no perception deadline miss", perc.get("misses", 1) == 0))
    if monitor or "dom" in last:   # 0.6.0 on: the operating-domain monitor's verdict per frame
        dom = last.get("dom", {})
        checks.append(("perception's monitor flagged frames outside its trained domain",
                       dom.get("frames", 0) > 0))
        unsafe = [f for f in frames if f.get("dom", {}).get("out") and f["raw"] == "CLEAR"
                  and 0 < f["obst"] < LANE_RULE_M and f["cls"] == "CLEAR"]
        checks.append(("no out-of-domain CLEAR moved the car towards an obstacle in its lane", not unsafe))
    bad = 0
    for name, ok in checks:
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}")
        bad += not ok
    print(result.strip())
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], "--strict-rt" in sys.argv, "--monitor" in sys.argv))
