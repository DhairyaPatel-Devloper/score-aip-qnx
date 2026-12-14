#!/usr/bin/env python3
"""tools/compare_results.py refuses a directory that is not a run.

A mistyped results directory must not be read as an empty run: with
--write it would replace the measured table in docs/RESULTS.md with "not
recorded" everywhere.

SPDX-License-Identifier: Apache-2.0
"""
import os
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOL = [sys.executable, os.path.join(ROOT, "tools", "compare_results.py")]
LINUX = os.path.join(ROOT, "results", "linux-20261213")
fails = 0


def check(ok, what):
    global fails
    print("  [%s] %s" % ("PASS" if ok else "FAIL", what))
    fails += 0 if ok else 1


def run(*args):
    return subprocess.run(TOOL + list(args), capture_output=True, text=True)


with tempfile.TemporaryDirectory() as t:
    doc = os.path.join(t, "RESULTS.md")
    with open(doc, "w") as f:
        f.write("before\n<!-- compare:start -->\nthe measured table\n<!-- compare:end -->\nafter\n")
    r = run(LINUX, os.path.join(t, "qnx-typo"), "--write", doc)
    check(r.returncode != 0 and "no such directory" in r.stderr, "a directory that does not exist is refused")
    check("the measured table" in open(doc).read(), "and the document is left alone")
    empty = os.path.join(t, "qnx-empty")
    os.mkdir(empty)
    r = run(LINUX, empty, "--write", doc)
    check(r.returncode != 0 and "no results.txt" in r.stderr, "a directory without results.txt is refused with --write")
    check("the measured table" in open(doc).read(), "and the document is left alone")
    r = run(LINUX, empty)
    check(r.returncode == 0 and "not recorded" in r.stdout and "no results.txt" in r.stderr,
          "without --write it prints the table, with a warning")
    shutil.copy(os.path.join(LINUX, "results.txt"), os.path.join(empty, "results.txt"))
    r = run(LINUX, empty, "--write", doc)
    check(r.returncode == 0 and "the measured table" not in open(doc).read(), "a real run is written")

print("test_compare_results: %d failed" % fails)
sys.exit(1 if fails else 0)
