#!/usr/bin/env python3
"""Check a demo_drive JSON trace: every scripted decision happened.

  check_drive.py trace.jsonl [--strict-rt]

Fails unless: three forged packages were refused (identity conflict, hash
mismatch, untrusted signature), the signed upgrade activated, the injected
health failure rolled back, the blinded sensor was classified SENSOR_FAULT,
no collision, plans were produced, and (with --strict-rt) no perception
deadline was missed. Traces that carry them also need the priority each
request ran at inside the service and the planner's CPU time; on QNX, with
real-time priorities granted, perception must have run at its client's
priority (message-driven priority inheritance).

SPDX-License-Identifier: Apache-2.0
"""
import json
import sys


def main(path: str, strict: bool) -> int:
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
    perc, plan = last.get("perc", {}), last.get("plan", {})
    if "served_prio" in perc:
        checks.append(("service reported the priority it ran at", perc["served_prio"] >= 0))
        if last.get("os") == "qnx" and perc.get("rt"):
            checks.append(("perception ran at its client's priority (QNX inheritance)",
                           perc["served_prio"] == perc.get("prio")))
    if "cpu_ms" in plan:
        checks.append(("planner CPU time measured", plan["cpu_ms"] > 0))
    if strict:
        checks.append(("no perception deadline miss", perc.get("misses", 1) == 0))
    bad = 0
    for name, ok in checks:
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}")
        bad += not ok
    print(result.strip())
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], "--strict-rt" in sys.argv))
