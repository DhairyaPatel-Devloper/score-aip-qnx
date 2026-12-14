#!/usr/bin/env python3
"""aipkg and the operating-domain monitor: verify checks it, domain shows it.

Usage: tests/test_aipkg_monitor.py <fixtures dir from tests/make_fixtures.py>

SPDX-License-Identifier: Apache-2.0
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
AIPKG = [sys.executable, os.path.join(ROOT, "tools", "aipkg.py")]


def run(*args):
    p = subprocess.run([*AIPKG, *args], capture_output=True, text=True)
    return p.returncode, p.stdout + p.stderr


def main(fx):
    pub = os.path.join(fx, "trust", "dev.pub")
    checks = []
    rc, out = run("verify", os.path.join(fx, "pkgs", "perception-1.0.0"), "--pub", pub)
    checks.append(("verify accepts perception with its monitor", rc == 0 and "monitor ok" in out, out))
    rc, out = run("verify", os.path.join(fx, "bad", "monitor-mismatch"), "--pub", pub)
    checks.append(("verify refuses a signed monitor made for another input size",
                   rc != 0 and "MONITOR_INVALID" in out, out))
    rc, out = run("domain", os.path.join(fx, "pkgs", "perception-1.0.0"))
    want = ["ego_speed", "2.92", "35.08", "m/s", "range[0..63]", "0 = no reading", "novelty threshold 1.20"]
    checks.append(("domain prints what perception was trained on",
                   rc == 0 and all(w in out for w in want), out))
    rc, out = run("domain", os.path.join(fx, "pkgs", "planner-1.0.0"))
    checks.append(("domain says when a package has no monitor", rc == 0 and "no operating-domain monitor" in out, out))
    bad = 0
    for name, ok, out in checks:
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}")
        if not ok:
            bad += 1
            print("    " + out.strip().replace("\n", "\n    "))
    print(f"test_aipkg_monitor: {len(checks) - bad} passed, {bad} failed")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1]))
