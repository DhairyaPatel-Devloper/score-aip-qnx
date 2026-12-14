#!/usr/bin/env python3
"""Run the codelab as a reader would, and check what it says it prints.

Every ```sh block of docs/CODELAB.md runs, in order, in one bash process
started at the repository root, so exported variables and background jobs
carry from one step to the next exactly as in a reader's terminal. The
output block that follows a ```sh block (a bare ``` fence) is what that
step must print: each of its lines has to appear, in order, among the lines
the block printed. Other lines may come between them (a service's log, for
instance), so a step that prints something extra still passes, and one that
fails to print what the document shows does not.

Before comparing, both sides are normalised: hex hashes become H, every
number becomes 0 (times, pids, sizes and counts change from run to run),
"1 call" and "2 calls" read the same, and runs of spaces become one. In an
expected line "..." matches anything; a line of just "..." stands for lines
the document leaves out.

Two HTML comments, invisible on GitHub, steer the check. Put on the line
before a fence:

  <!-- check: skip (why) -->    a ```sh block that is not run (cloning and
                                building, a server that runs until Ctrl-C)
  <!-- check: loose (why) -->   an output block whose content depends on
                                the machine's speed: only the first word of
                                each of its lines is compared
  <!-- check: loose, optional 4 (why) -->
                                line 4 of the block may be missing (output a
                                slower machine does not reach, such as a
                                partial plan before a short deadline)

The reason in parentheses is optional and only for the reader of the source.

  python3 tools/check_codelab.py [--doc docs/CODELAB.md] [--clean] [--show]

--clean removes what an earlier run left in /tmp/codelab first; without it
the check refuses to start if /tmp/codelab exists, so it never deletes a
reader's own work. --show prints what every step printed. Exit status 0
when every step printed what the document shows.

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import glob
import os
import re
import shutil
import signal
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WORK = "/tmp/codelab"


class Block:
    def __init__(self, step, kind, lines, flags, lineno):
        self.step, self.kind, self.lines, self.flags, self.lineno = step, kind, lines, flags, lineno
        self.expected = None          # for an sh block: the output block after it


def parse(path):
    """The ```sh blocks of the document, each with the output block after it."""
    blocks, step, flags, pending = [], "(before the first step)", set(), None
    lines = open(path, encoding="utf-8").read().split("\n")
    i = 0
    while i < len(lines):
        line = lines[i]
        if line.startswith("## "):
            step, pending = line[3:].strip(), None
        m = re.fullmatch(r"<!--\s*check:\s*([a-z]+(?: \d+)*(?:\s*,\s*[a-z]+(?: \d+)*)*)(?:\s+\(.*\))?\s*-->", line.strip())
        if m:
            flags |= {f.strip() for f in m.group(1).split(",")}
            i += 1
            continue
        if line.startswith("```"):
            lang, start = line[3:].strip(), i
            body = []
            i += 1
            while i < len(lines) and lines[i].strip() != "```":
                body.append(lines[i])
                i += 1
            if lang == "sh":
                b = Block(step, "sh", body, flags, start + 1)
                blocks.append(b)
                pending = b
            elif lang == "" and pending is not None:
                pending.expected = Block(step, "out", body, flags, start + 1)
                pending = None
            else:
                pending = None        # other code (C, a QNX listing) ends the pairing
            flags = set()
        elif line.strip() and not line.startswith("<!--"):
            if pending is not None and not line.startswith("```"):
                pending = None        # prose between a command and an output: not its output
            flags = set()
        i += 1
    return blocks


HEX = re.compile(r"\b(?=[0-9a-f]*[a-f])[0-9a-f]{8,}\b")
NUM = re.compile(r"-?\d+(?:\.\d+)*")     # the sign too: -0.000 and 0.000 read alike
PLURAL = re.compile(r"\b0 (\w+?)s\b")


def norm(line):
    line = HEX.sub("H", line.rstrip())
    line = NUM.sub("0", line)
    line = PLURAL.sub(r"0 \1", line)
    return re.sub(r"\s+", " ", line).strip()


def matcher(expected_line, loose):
    if loose:
        word = norm(expected_line).split(" ")[0]
        return lambda actual: norm(actual).split(" ")[0] == word
    parts = [re.escape(p) for p in norm(expected_line).split("...")]
    rx = re.compile(".*".join(parts))
    return lambda actual: rx.fullmatch(norm(actual)) is not None


def compare(expected, actual):
    """None if every expected line appears in order in actual, else the first
    expected line that does not."""
    loose = "loose" in expected.flags
    optional = {int(n) for f in expected.flags if f.startswith("optional") for n in f.split()[1:]}
    pos = 0
    for k, want in enumerate(expected.lines, 1):
        if not want.strip() or want.strip() == "...":
            continue
        ok = matcher(want, loose)
        at = pos
        while at < len(actual) and not ok(actual[at]):
            at += 1
        if at == len(actual):
            if k in optional:
                continue      # a line a slower machine does not reach
            return want
        pos = at + 1
    return None


def run(blocks, timeout):
    script = ["set +e", "exec 2>&1", "cd " + _q(ROOT)]
    for n, b in enumerate(blocks):
        script.append(f'echo "@@begin {n}@@"')
        script.extend(b.lines)
        script.append(f'echo "@@end {n} $?@@"')
    script.append("kill $(jobs -p) 2>/dev/null; wait 2>/dev/null")   # what the reader leaves running
    p = subprocess.Popen(["bash", "--noprofile", "--norc", "-c", "\n".join(script)],
                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                         start_new_session=True)
    try:
        out, _ = p.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        os.killpg(p.pid, signal.SIGKILL)
        out, _ = p.communicate()
        out += "\n@@timeout@@\n"
    per = {}
    cur = None
    for line in out.split("\n"):
        m = re.fullmatch(r"@@begin (\d+)@@", line)
        if m:
            cur = int(m.group(1))
            per[cur] = []
            continue
        if re.fullmatch(r"@@end (\d+) (\d+)@@", line):
            cur = None
            continue
        if cur is not None:
            per[cur].append(line)
    return per, out


def _q(s):
    return "'" + s.replace("'", "'\\''") + "'"


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--doc", default=os.path.join(ROOT, "docs", "CODELAB.md"))
    ap.add_argument("--clean", action="store_true", help="remove an earlier run's /tmp/codelab first")
    ap.add_argument("--show", action="store_true", help="print what every step printed")
    ap.add_argument("--timeout", type=int, default=300)
    a = ap.parse_args()

    if os.path.exists(WORK):
        if not a.clean:
            sys.exit(f"codelab: {WORK} exists (an earlier run, or your own work); "
                     "remove it or pass --clean")
        shutil.rmtree(WORK)
    if a.clean:
        for f in glob.glob("/dev/shm/scoreai-bb_tmp_codelab_sock*"):
            os.remove(f)

    blocks = [b for b in parse(a.doc) if "skip" not in b.flags]
    skipped = [b for b in parse(a.doc) if "skip" in b.flags]
    per, raw = run(blocks, a.timeout)

    failed = 0
    checked = 0
    for n, b in enumerate(blocks):
        got = per.get(n)
        if a.show:
            print(f"--- {b.step} (CODELAB.md line {b.lineno})")
            print("\n".join(got if got is not None else ["(did not run)"]))
        if b.expected is None:
            continue
        checked += 1
        if got is None:
            print(f"codelab: FAILED {b.step}: the block at line {b.lineno} did not run")
            failed += 1
            continue
        miss = compare(b.expected, got)
        if miss is None:
            print(f"codelab: ok      {b.step} (line {b.lineno})")
        else:
            failed += 1
            print(f"codelab: FAILED  {b.step} (line {b.lineno})")
            print(f"  the document shows: {miss.strip()}")
            print("  the step printed:")
            for line in got[-15:]:
                print("    " + line)
    if "@@timeout@@" in raw:
        print(f"codelab: FAILED  the run did not finish within {a.timeout} s")
        failed += 1
    print(f"codelab: {checked - failed if failed <= checked else 0} of {checked} outputs as shown, "
          f"{len(blocks)} command blocks run, {len(skipped)} skipped "
          f"({', '.join(sorted({b.step.split('.')[0] for b in skipped}))})")
    print("codelab: PASS" if not failed else f"codelab: FAIL ({failed})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
