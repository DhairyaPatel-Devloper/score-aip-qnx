#!/usr/bin/env python3
"""Check every relative link and anchor in the repository's Markdown.

For README.md and every .md file under docs/, policy/ and models/ (not
third_party/): each [text](target) and ![alt](target) whose target is not a
URL must name a file or directory that exists, and a #anchor must name a
heading of the file it points into (GitHub's rule: lower case, punctuation
dropped except - and _, spaces become -, a repeated heading gets -1, -2).
Links inside code blocks and inline code are not links.

A path named in inline code, such as `docs/RESULTS.md` or `core/aip_core.c`,
is checked too when it starts with one of the repository's top-level
directories; globs and <placeholders> are left alone, and so is build/,
which the build makes.

  python3 tools/check_links.py        exit status 1 if any link is broken

SPDX-License-Identifier: Apache-2.0
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# files whose links are relative to another repository, and why
SKIP = {
    "docs/codelab/claat_head.md": "a template for qnx/codelabs; its image sits next to the codelab there",
}
NAMED = re.compile(r"`((?:docs|tools|tests|core|client|os|include|demo|scripts|models|policy|backends"
                   r"|results|third_party|\.github)/[A-Za-z0-9_./*<>-]+)`")
LINK = re.compile(r"!?\[(?:[^\]\\]|\\.)*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)")


def files():
    yield os.path.join(ROOT, "README.md")
    for top in ("docs", "policy", "models"):
        for d, _, names in os.walk(os.path.join(ROOT, top)):
            for n in sorted(names):
                if n.endswith(".md"):
                    yield os.path.join(d, n)


def strip_code(text):
    """The text with fenced blocks and inline code blanked, lines kept."""
    out, fence = [], None
    for line in text.split("\n"):
        m = re.match(r"^\s*(```|~~~)", line)
        if m:
            fence = None if fence == m.group(1) else (fence or m.group(1))
            out.append("")
            continue
        out.append("" if fence else re.sub(r"`[^`]*`", "", line))
    return out


def slugs(path):
    seen, result = {}, set()
    for line in strip_code(open(path, encoding="utf-8").read()):
        m = re.match(r"^#{1,6}\s+(.*?)\s*#*\s*$", line)
        if not m:
            continue
        title = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", m.group(1))   # [text](url) -> text
        s = re.sub(r"[^\w\- ]", "", title.lower()).replace(" ", "-")
        n = seen.get(s, 0)
        seen[s] = n + 1
        result.add(s if n == 0 else "%s-%d" % (s, n))
    return result


def main():
    broken = 0
    checked = named = 0
    for f in files():
        if os.path.relpath(f, ROOT) in SKIP:
            continue
        text = open(f, encoding="utf-8").read()
        for lineno, line in enumerate(strip_code(text), 1):
            for m in LINK.finditer(line):
                target = m.group(1)
                if re.match(r"^[a-z][a-z0-9+.-]*:", target):      # http:, https:, mailto:, computer:
                    continue
                checked += 1
                path, _, anchor = target.partition("#")
                full = f if not path else os.path.normpath(os.path.join(os.path.dirname(f), path))
                rel = os.path.relpath(f, ROOT)
                if not os.path.exists(full):
                    print("%s:%d: no such file: %s" % (rel, lineno, target))
                    broken += 1
                elif anchor and full.endswith(".md") and anchor not in slugs(full):
                    print("%s:%d: no heading for #%s in %s" % (rel, lineno, anchor, os.path.relpath(full, ROOT)))
                    broken += 1
        for lineno, line in enumerate(text.split("\n"), 1):
            for m in NAMED.finditer(line):
                p = m.group(1).rstrip(".,;:/")
                if any(c in p for c in "*<>"):
                    continue
                named += 1
                if not os.path.exists(os.path.join(ROOT, p)):
                    print("%s:%d: names %s, which does not exist" % (os.path.relpath(f, ROOT), lineno, p))
                    broken += 1
    print("check_links: %d relative links and %d named paths, %d broken" % (checked, named, broken))
    return 1 if broken else 0


if __name__ == "__main__":
    sys.exit(main())
