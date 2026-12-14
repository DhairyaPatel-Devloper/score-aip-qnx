#!/usr/bin/env python3
"""tests/test_check_codelab.py - the codelab checker's comparison rules.

An output block marked `loose` compares only the first word of each line;
`optional N` lets line N of the block be missing (a step whose output depends
on the machine's speed, like a partial plan a slow runner never reaches).

SPDX-License-Identifier: Apache-2.0
"""
import os
import sys
import tempfile

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
import check_codelab as cc  # noqa: E402

DOC = """## 7. A step

```sh
echo hi
```

<!-- check: loose, optional 4 (a slow machine may not reach the partial plan) -->
```
planner 1.0.0: success, 57 tokens
PLAN EMERGENCY BRAKE, sound horn.
planner 1.0.0: deadline reached, partial result, 36 tokens
PLAN EMERGENCY BRAKE, ...
planner 1.0.0: deadline reached, no result, 0 tokens
```

<!-- check: loose -->
```
planner a
PLAN b
planner c
```
"""

fails = 0


def check(cond, what):
    global fails
    print(("ok   " if cond else "FAIL ") + what)
    fails += not cond


with tempfile.NamedTemporaryFile("w", suffix=".md", delete=False) as f:
    f.write(DOC)
blocks = cc.parse(f.name)
os.unlink(f.name)
exp = [b.expected for b in blocks if getattr(b, "expected", None)]
check(len(exp) == 1, "the sh block has its output block")
first = exp[0]
fast = ["planner x", "PLAN y", "planner z", "PLAN partial", "planner w"]
slow = ["installed planner", "planner x", "PLAN y", "planner z", "planner w"]
check(cc.compare(first, fast) is None, "a fast machine's output matches")
check(cc.compare(first, slow) is None, "a slow machine without the optional partial plan matches")
check(cc.compare(first, ["planner x", "PLAN y"]) is not None, "a missing required line still fails")
plain = cc.Block("s", "out", ["planner a", "PLAN b", "planner c"], {"loose"}, 1)
check(cc.compare(plain, ["planner a", "planner c"]) is not None, "without optional, every line is required")
print(f"test_check_codelab: {fails} failed")
sys.exit(1 if fails else 0)
