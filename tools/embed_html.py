#!/usr/bin/env python3
"""Embed demo/drive_ui.html into demo/drive_ui.h as a C string.

The header is committed, so building on a QNX host needs no Python; run this
(or `make demo/drive_ui.h`) after editing the HTML.

SPDX-License-Identifier: Apache-2.0
"""
import sys


def c_line(raw: bytes) -> str:
    out = []
    for b in raw:
        ch = chr(b)
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "?":
            out.append("\\?")          # no trigraphs, ever
        elif 0x20 <= b < 0x7F:
            out.append(ch)
        else:
            out.append("\\%03o" % b)
    return '"' + "".join(out) + '"'


def main(src: str, dst: str) -> None:
    data = open(src, "rb").read()
    lines = data.splitlines(keepends=True)
    body = "\n".join("    " + c_line(l) for l in lines)
    open(dst, "w").write(
        "/* Generated from demo/drive_ui.html by tools/embed_html.py. Do not edit. */\n"
        "/* SPDX-License-Identifier: Apache-2.0 */\n"
        "#ifndef DRIVE_UI_H\n#define DRIVE_UI_H\n"
        "static const char drive_ui_html[] =\n" + body + ";\n#endif\n")


if __name__ == "__main__":
    main(sys.argv[1] if len(sys.argv) > 1 else "demo/drive_ui.html",
         sys.argv[2] if len(sys.argv) > 2 else "demo/drive_ui.h")
