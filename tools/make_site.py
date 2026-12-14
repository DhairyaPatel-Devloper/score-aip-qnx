#!/usr/bin/env python3
"""Make what Twinlane's site needs from the repository, then build it.

  python3 tools/make_site.py --results results/qnx-20261214-1801 [--build]

The site (site/) is Fumadocs on Next.js, exported as static files. Its
hand-written pages live in site/content/docs and site/app; this script
writes the rest, all of it gitignored and all of it read from the
repository so the site cannot drift from the code or the run:

  site/lib/gen/data.ts            every number, chart and picture the pages
                                  show, from the results folders
  site/content/docs/reference/    the CLI (scoreai help), the C API
                                  (include/scoreai.h), the wire protocol
                                  (include/aip_proto.h), the dashboard's HTTP
                                  and SSE endpoints (a frame of the QNX trace),
                                  the service's options (score-aip -h)
  site/content/docs/guides/       the codelab, the QNX runbook, the judges'
  site/content/docs/project/      page and the other docs, as Markdown
  site/public/...                 the replays (QNX and Linux), the gallery,
                                  the story pictures, the results files

--build then runs npm install and next build; site/out is the folder to
publish (Cloudflare Pages: npx wrangler pages deploy site/out).

SPDX-License-Identifier: Apache-2.0
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import illustrations as ill  # noqa: E402
from twinlane import (REPO_URL, ROOT, compare_cells, cpu_bars, drive_chart, latency_chart, load_run,  # noqa: E402
                      num, scorecard_chart)

SITE = os.path.join(ROOT, "site")
PUB = os.path.join(SITE, "public")
DOCS = os.path.join(SITE, "content", "docs")
GEN_PUB = ("replay", "gallery", "story", "results", "brand")
GEN_DOCS = ("guides", "project", "reference")

# Repository docs carried as Markdown: (file, folder, slug, title, description)
CARRIED = [
    ("docs/JUDGES.md", "guides", "judges", "For judges", "One minute, two minutes, then each criterion with the code and the output that show it."),
    ("docs/EXPLAIN.md", "guides", "explain", "Explain it to anyone", "How to explain Twinlane to someone who knows nothing: the setup, the dashboard point by point, the words to use."),
    ("docs/CODELAB.md", "guides", "codelab", "Codelab", "Seventeen steps on the service, every command and output checked in CI."),
    ("docs/RUNBOOK_QNX.md", "guides", "runbook-qnx", "Run it on QNX", "Build and run on QNX OS 8.0, in QEMU or on hardware."),
    ("docs/SAFETY_CASE.md", "project", "safety-case", "Safety case", "The safety argument in the terms of ISO 26262 and ISO/PAS 8800."),
    ("SECURITY.md", "project", "security", "Security", "Threats, controls and where each is in the code."),
    ("docs/AUDIT.md", "project", "audit", "Audit", "Static analysis, fuzzing, and every QNX API checked against its documentation."),
    ("docs/ARCHITECTURE.md", "project", "architecture-notes", "Architecture notes", "The full architecture document from the repository."),
    ("docs/FORMATS.md", "project", "formats", "Formats", "The package, deployment and trace formats in detail."),
    ("docs/SPEC_MAPPING.md", "project", "s-core-mapping", "S-CORE mapping", "What of the Eclipse S-CORE AI Platform request is implemented, and how."),
    ("docs/RESULTS.md", "project", "results-tables", "Results tables", "Every measured number, QNX next to Linux."),
    ("docs/UPSTREAM.md", "project", "upstream", "Upstream work", "Findings and pull requests sent to Eclipse S-CORE and QNX."),
    ("docs/PRD.md", "project", "requirements", "Requirements", "What the product must do, and where each requirement is met."),
    ("docs/ROADMAP.md", "project", "roadmap", "Roadmap", "What comes next."),
    ("docs/CHANGELOG.md", "project", "changelog", "Changelog", "Every release and what it changed."),
    ("docs/BRAND.md", "project", "brand", "Brand", "Twinlane's name, mark, colours and type."),
]

ICON = {"judges": "Badge", "explain": "Teach", "codelab": "Terminal", "runbook-qnx": "Rocket", "safety-case": "Shield", "security": "Lock",
        "audit": "Activity", "architecture-notes": "Layers", "formats": "File", "s-core-mapping": "Route",
        "results-tables": "Chart", "upstream": "Flag", "requirements": "Book", "roadmap": "Road", "changelog": "Refresh",
        "brand": "Idea"}

RESULT_FILES = ("summary.txt", "check_drive.txt", "compare.md", "results.txt", "kernel_trace.md", "kernel_trace.svg",
                "target.txt", "lifecycle.txt", "status.txt", "status_live.txt", "status_file.txt", "models.txt", "admission.txt", "secpol.txt", "safety_gate.txt",
                "restart.txt", "death.txt", "budget.txt", "priority.txt", "odd.txt", "nocode.txt", "build.log", "file.txt")


def clean():
    for d in GEN_PUB:
        shutil.rmtree(os.path.join(PUB, d), ignore_errors=True)
    for d in GEN_DOCS:
        shutil.rmtree(os.path.join(DOCS, d), ignore_errors=True)
    shutil.rmtree(os.path.join(SITE, "lib", "gen"), ignore_errors=True)


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    open(path, "w").write(text)


def fm(title, description, source=None, icon=None):
    extra = (f"source: {json.dumps(source)}\n" if source else "") + (f"icon: {icon}\n" if icon else "")
    return f"---\ntitle: {json.dumps(title)}\ndescription: {json.dumps(description)}\n{extra}---\n\n"


# ------------------------------------------------------------- carried docs

def carry_docs():
    known = {path: f"/docs/{folder}/{slug}" for path, folder, slug, _, _ in CARRIED}
    known["README.md"] = "/docs"
    os.makedirs(os.path.join(PUB, "brand", "docs"), exist_ok=True)
    for path, folder, slug, title, desc in CARRIED:
        src = os.path.join(ROOT, path)
        if not os.path.exists(src):
            continue
        text = open(src).read()
        text = re.sub(r"\A# .*\n+", "", text)                        # the page shows its title
        text = re.sub(r"<picture>.*?</picture>", "", text, flags=re.S)
        text = re.sub(r"<!--.*?-->\n?", "", text, flags=re.S)       # checker hints and notes
        # a heading is already a link to itself: a link inside it would nest one <a> in another
        text = re.sub(r"^(#{1,6} .*)$", lambda m: re.sub(r"\[([^\]]+)\](\([^)]*\)|\[[^\]]*\])?", r"\1", m.group(1)),
                      text, flags=re.M)

        def link(m):
            label, href = m.group(1), m.group(2)
            if re.match(r"^(https?:|mailto:|#)", href):
                return m.group(0)
            base, _, frag = href.partition("#")
            frag = "#" + frag if frag else ""
            target = os.path.normpath(os.path.join(os.path.dirname(path), base)) if base else path
            if target in known:
                return f"[{label}]({known[target]}{frag})"
            if re.search(r"\.(png|svg|jpg|gif)$", target) and os.path.exists(os.path.join(ROOT, target)):
                dst = target.replace("/", "_")
                shutil.copy(os.path.join(ROOT, target), os.path.join(PUB, "brand", "docs", dst))
                return f"[{label}](/brand/docs/{dst})"
            kind = "tree" if os.path.isdir(os.path.join(ROOT, target)) else "blob"
            return f"[{label}]({REPO_URL}/{kind}/main/{target}{frag})"
        text = re.sub(r"(?<!!)\[([^\]]+)\]\(([^)\s]+)\)", link, text)

        def img(m):
            alt, srcp = m.group(1), m.group(2)
            if re.match(r"^https?:", srcp):
                return m.group(0)
            target = os.path.normpath(os.path.join(os.path.dirname(path), srcp))
            if os.path.exists(os.path.join(ROOT, target)):
                dst = target.replace("/", "_")
                shutil.copy(os.path.join(ROOT, target), os.path.join(PUB, "brand", "docs", dst))
                return f"![{alt}](/brand/docs/{dst})"
            return f"*{alt}*"
        text = re.sub(r"!\[([^\]]*)\]\(([^)\s]+)\)", img, text)
        text += f"\n\n---\n\n*From [{path}]({REPO_URL}/blob/main/{path}) in the repository.*\n"
        write(os.path.join(DOCS, folder, slug + ".md"), fm(title, desc, path, ICON.get(slug)) + text)
    write(os.path.join(DOCS, "guides", "meta.json"), json.dumps(
        {"title": "Guides", "icon": "Book", "pages": ["judges", "explain", "codelab", "runbook-qnx"]}, indent=1) + "\n")
    write(os.path.join(DOCS, "project", "meta.json"), json.dumps(
        {"title": "Project documents", "icon": "File", "pages": [s for _, f, s, _, _ in CARRIED if f == "project"]}, indent=1) + "\n")


# ---------------------------------------------------------------- reference

def esc_mdx(s):
    return s.replace("{", "&#123;").replace("}", "&#125;").replace("<", "&lt;").replace(">", "&gt;")


def ref_cli():
    exe = os.path.join(ROOT, "build", "linux", "scoreai")
    helptext = subprocess.run([exe, "help"], capture_output=True, text=True).stdout if os.path.exists(exe) else ""
    cmds = []
    cur = None
    for line in helptext.splitlines():
        m = re.match(r"^  ([a-z]+)(.*?)\s{2,}(\S.*)$", line)
        if m and not line.startswith("  -p"):
            cur = [m.group(1), (m.group(1) + m.group(2)).strip(), m.group(3).strip()]
            cmds.append(cur)
        elif cur and line.startswith("      ") and line.strip():
            extra = line.strip()
            if extra.startswith("|"):
                parts = re.split(r"\s{2,}", extra, maxsplit=1)
                cur[1] += " " + parts[0]
                if len(parts) > 1:
                    cur[2] += " " + parts[1]
            else:
                cur[2] += " " + extra
    examples = {
        "status": "scoreai status", "wait": "scoreai wait -t 10", "top": "scoreai top -i 500",
        "models": "scoreai models", "pkg": "scoreai pkg install models/packages/planner-1.0.0",
        "plan": 'scoreai plan -d 15 "SCENE pedestrian 18m ego 42kmh wet"', "perceive": "scoreai perceive -s 12 9.5",
        "crash": "scoreai crash", "freeze": "scoreai freeze", "blackbox": "scoreai blackbox", "version": "scoreai version",
    }
    out = [fm("scoreai: the command line", "Every command of the scoreai tool, from its own help text.", "tools/scoreai_cli.c", "Terminal")]
    out.append("`scoreai` talks to the service through the same client library an application uses. On QNX it opens "
               "`/dev/score/aip` (or `$SCOREAI_DEVICE`); on Linux the UNIX socket in `$SCOREAI_SOCKET`.\n\n")
    out.append("```sh title=\"usage\"\nscoreai [-p path] <command> [options]\n```\n\n")
    for name, syn, desc in cmds:
        out.append(f"## {name}\n\n{esc_mdx(desc[0].upper() + desc[1:])}.\n\n```sh\n{syn}\n```\n\n")
        if name in examples:
            out.append(f"```sh title=\"example\"\n{examples[name]}\n```\n\n")
    out.append("## The full help text\n\n```text\n" + helptext.strip() + "\n```\n")
    return "".join(out)


def ref_service():
    exe = os.path.join(ROOT, "build", "linux", "score-aip")
    txt = subprocess.run([exe, "-h"], capture_output=True, text=True) if os.path.exists(exe) else None
    helptext = ((txt.stdout + txt.stderr) if txt else "").replace(exe, "score-aip").strip()
    out = [fm("score-aip: the service", "The service's options, its environment, and what each switch turns on.", "os/qnx/aip_server_qnx.c", "Cpu")]
    out.append("One process serves every model. Start it once at boot, supervised:\n\n")
    out.append("```sh title=\"QNX OS 8.0\"\nscore-aip -W -Q cpu=1 -S /data/scoreai/store -K /data/scoreai/trust -c /data/scoreai/deploy.conf\n```\n\n")
    out.append("<Callout title=\"On QNX\">The service is a resource manager at `/dev/score/aip`, with its live state as "
               "a file at `/dev/score/status`. `-W` runs it under its own supervisor, `-Q` sets the co-pilot lane's sporadic "
               "workers (priority, budget, period, CPU), and `-X` gives up `prot_exec` once it serves.</Callout>\n\n")
    out.append("## Options and environment\n\n```text\n" + helptext + "\n```\n")
    return "".join(out)


def parse_header(path):
    """include/scoreai.h: status codes, package errors, structs, functions by section."""
    src = open(path).read()
    codes = re.findall(r"#define (SCOREAI_E\w+)\s+(-?\d+)\s*/\*\s*(.*?)\s*\*/", src, re.S)
    codes = [(n, v, re.sub(r"\s+", " ", d)) for n, v, d in codes]
    pkg = re.findall(r"^\s+(SCOREAI_PKG_\w+)", src, re.M)
    structs = []
    for m in re.finditer(r"(?:/\*((?:(?!\*/).)*)\*/\s*)?typedef struct \{(.*?)\} (scoreai_\w+_t);", src, re.S):
        doc, body, name = m.group(1) or "", m.group(2), m.group(3)
        fields = []
        for f in re.finditer(r"^\s*([a-z_0-9 \*]+?)\s+([\w, \*\[\]0-9]+);[ \t]*(?:/\*((?:(?!\*/).)*?)\*/)?", body, re.M | re.S):
            ftype, names, fdoc = f.group(1).strip(), f.group(2), re.sub(r"\s+", " ", f.group(3) or "").strip()
            for nm in [n.strip() for n in names.split(",")]:
                arr = re.match(r"(\w+)\[(\d+)\]", nm)
                fields.append((arr.group(1) if arr else nm.lstrip("*"),
                               ftype + ("*" if nm.startswith("*") else "") + (f"[{arr.group(2)}]" if arr else ""), fdoc))
        structs.append((name, re.sub(r"\s*\n\s*\*?\s*", " ", doc).strip(), fields))
    sections, sec, pending = [], None, []
    lines = src.splitlines()
    i = 0
    while i < len(lines):
        line = lines[i]
        m = re.match(r"/\* ---- (.+?) -+ \*/", line)
        if m:
            sec = [m.group(1), []]
            sections.append(sec)
            pending = []
        elif line.startswith("/*") and sec is not None:
            block = [line]
            while not lines[i].rstrip().endswith("*/"):
                i += 1
                block.append(lines[i])
            pending = block
        elif sec is not None and re.match(r"^[a-z].*\bscoreai_\w+\(", line):
            proto = line
            while not re.sub(r"/\*.*?\*/", "", proto).rstrip().endswith(";"):
                i += 1
                proto += "\n" + lines[i]
            inline = re.search(r";\s*/\*\s*(.*?)\s*\*/\s*$", proto, re.S)
            proto_clean = re.sub(r"\s*/\*.*?\*/", "", proto, flags=re.S).strip()
            doc = " ".join(re.sub(r"^\s*/?\*+/?\s?", "", l).strip() for l in pending).replace("*/", "").strip()
            if inline:
                doc = (doc + " " + re.sub(r"\s+", " ", inline.group(1))).strip()
            name = re.search(r"\b(scoreai_\w+)\(", proto_clean).group(1)
            sec[1].append((name, proto_clean, doc))
            pending = []
        elif line.strip() and not line.startswith(" ") and not line.startswith("/*") and not line.startswith("#"):
            pending = []
        i += 1
    return codes, pkg, structs, [s for s in sections if s[1]]


def ref_c_api():
    codes, pkg, structs, sections = parse_header(os.path.join(ROOT, "include", "scoreai.h"))
    out = [fm("C client API", "libscoreai: every function, type and status code, from include/scoreai.h.", "include/scoreai.h", "Code")]
    out.append("Applications link `libscoreai` and include `scoreai.h`. The same calls work against the QNX service "
               "(messages to a resource manager) and the Linux one (a UNIX socket). On QNX a connection may be shared "
               "by threads; on Linux use one per thread.\n\n")
    out.append("""```c title="a brake request with a 10 ms deadline"
#include "scoreai.h"

scoreai_t c;
scoreai_session_t s;
scoreai_open(&c, NULL);                         /* /dev/score/aip on QNX */
scoreai_load(c, "perception", "^1.0.0", &s, NULL);
float scan[64], out[4];
scoreai_request_t rq = { .input = scan, .input_size = sizeof scan,
                         .output = out, .output_capacity = sizeof out,
                         .deadline_ns = scoreai_deadline_from_ms(10) };
scoreai_result_t r;
int rc = scoreai_invoke(c, s, &rq, &r);         /* SCOREAI_EOK, or ETIMEOUT at 10 ms */
```

""")
    for title, funcs in sections:
        out.append(f"## {title[0].upper() + title[1:]}\n\n")
        for name, proto, doc in funcs:
            out.append(f"### {name}\n\n```c\n{proto}\n```\n\n")
            if doc:
                out.append(esc_mdx(doc) + "\n\n")
    out.append("## Types\n\n")
    for name, doc, fields in structs:
        out.append(f"### {name}\n\n" + (esc_mdx(doc) + "\n\n" if doc else ""))
        tt = {f: {"type": t, "description": d or " "} for f, t, d in fields}
        out.append(f"<TypeTable type={{{json.dumps(tt)}}} />\n\n")
    out.append("## Status codes\n\nEvery call returns one of these; `scoreai_strerror()` names it.\n\n| Code | Value | Meaning |\n|---|---|---|\n")
    for n, v, d in codes:
        out.append(f"| `{n}` | {v} | {esc_mdx(d)} |\n")
    out.append("\n## Package lifecycle errors\n\nThe names come from the Eclipse S-CORE AI Model Package draft "
               "(ai_platform PR #19); the last three are score-aip's own. `scoreai_pkg_strerror()` names them.\n\n")
    out.append("".join(f"- `{p}`\n" for p in pkg))
    return "".join(out)


def ref_protocol():
    src = open(os.path.join(ROOT, "include", "aip_proto.h")).read()
    ver = re.search(r"#define AIP_PROTO_VERSION\s+(\d+)", src).group(1)
    cmds = re.findall(r"(AIP_C_\w+)\s*=\s*(0x[0-9A-F]+),?\s*(?:/\*\s*(.*?)\s*\*/)?", src)
    what = {"STATUS": "service status: versions, counters, access, black box", "LOAD": "open a session on a model",
            "UNLOAD": "close a session", "INVOKE": "run a request with a deadline; the answer is the reply",
            "CANCEL": "cancel a session's request in flight", "MODEL_STATS": "per-model latency and monitor counters",
            "PKG": "package lifecycle: register, verify, activate, approve, rollback, remove, shadow",
            "PKG_LIST": "list packages and their states", "INVOKE_ASYNC": "start a request; its end is a pulse",
            "COLLECT": "fetch the result of a finished asynchronous request", "HELLO": "first request on a connection: versions"}
    out = [fm("Wire protocol", f"Protocol {ver}: the messages between libscoreai and the service, from include/aip_proto.h.", "include/aip_proto.h", "Workflow")]
    out.append("The same fixed-layout structs travel over both transports. On QNX each request is a `devctl()` on "
               "`/dev/score/aip`, a message to the resource manager: the kernel carries the client's priority to the "
               "service thread that receives it. On Linux each is one frame on a `SOCK_SEQPACKET` UNIX socket.\n\n")
    out.append(f"<Callout title=\"Versions\">The protocol is version {ver}. The first request on a connection is HELLO; a "
               "client and a service of different versions refuse each other with `SCOREAI_EVERSION`, also after a "
               "reconnect.</Callout>\n\n")
    out.append("| Command | Code | What it does |\n|---|---|---|\n")
    for name, code, c in cmds:
        k = name[len("AIP_C_"):]
        out.append(f"| `{name}` | `{code}` | {esc_mdx(what.get(k, c or ''))} |\n")
    out.append("\n## One brake request, message by message\n\n<Mermaid chart={`sequenceDiagram\n")
    out.append("""    participant C as Brake loop (priority 30)
    participant K as QNX kernel
    participant S as score-aip
    C->>K: devctl HELLO (protocol version)
    K->>S: message, received at priority 30
    S-->>C: MsgReplyv: versions agree
    C->>S: devctl LOAD perception ^1.0.0
    S-->>C: a session
    loop every 20 ms
      C->>S: devctl INVOKE, TimerTimeout 10 ms
      S-->>C: MsgReplyv: the decision
    end
`} />

""")
    out.append("## The header\n\n```c title=\"include/aip_proto.h (start)\"\n")
    out.append("\n".join(src.splitlines()[:60]) + "\n```\n")
    return "".join(out)


FRAME_DOC = {
    "t": "seconds since the drive started", "os": "qnx or linux", "tag": "the run's tag", "v": "speed, m/s",
    "obst": "distance to the obstacle in the ego lane, m (-1: none)", "kind": "what the obstacle is",
    "road": "dry, wet or icy", "cls": "the arbitrated decision: CLEAR, CAUTION, BRAKE, SENSOR_FAULT",
    "raw": "the model's own class before arbitration", "mode": "what the car does: CRUISE, CAUTION, AEB BRAKE, MRM STOP, STOPPED",
    "fault": "1 while the sensor fault is injected", "collisions": "collisions so far",
    "perc": "the safety lane: answers, p50, p99 and max (us), misses, deadline, priorities, jitter, model and IPC time",
    "dom": "the operating-domain monitor's verdict for this frame", "plan": "the co-pilot lane: the last plan and its timing",
    "load": "the assistant clients' load on the LLM", "svc": "the service: version, restarts, outage, QM scheduling, access",
    "models": "active versions and the last-known-good", "lat": "the latest perception latencies, us (a window)",
    "events": "lifecycle events since the last frame", "shadow": "the shadow version's live comparison",
}


def ref_http(q):
    frame = q["frames"][len(q["frames"]) // 2] if q["frames"] else {}
    kinds = {dict: "object", list: "array", str: "string", float: "number", int: "number"}
    tt = {k: {"type": kinds.get(type(v), "string"), "description": FRAME_DOC.get(k, " ")} for k, v in frame.items()}
    sample = json.dumps({k: frame[k] for k in list(frame)[:12]}, indent=1)
    out = [fm("Dashboard HTTP endpoints", "What demo_drive serves on port 8080: the page, the drive as server-sent events, and its latest state.", "demo/drive_http.h", "Api")]
    out.append("`demo_drive -H 8080` runs a small HTTP server on the target itself, QNX or Linux. Open the target's "
               "address in a browser: the page needs nothing else, no internet and no build step.\n\n")
    out.append("<Cards>\n<Card title=\"GET /\" description=\"The dashboard: one HTML page with its fonts inside (demo/drive_ui.html, embedded in the binary). Also at /index.html.\" />\n"
               "<Card title=\"GET /events\" description=\"text/event-stream: one JSON frame every 100 ms, for as long as the drive runs. At most 8 streams at once.\" />\n"
               "<Card title=\"GET /state\" description=\"application/json: the latest frame, once. For a script or a health check.\" />\n</Cards>\n\n")
    out.append("| Request | Answer |\n|---|---|\n| `GET /`, `GET /index.html` | `200`, `text/html`: the dashboard |\n"
               "| `GET /events` | `200`, `text/event-stream`: `data: {frame}` every 100 ms |\n"
               "| `GET /state` | `200`, `application/json`: the latest frame |\n| any other path | `404 Not Found` |\n"
               "| any other method | `405 Method Not Allowed` |\n\n")
    out.append("<Callout title=\"Not a general web server\">POSIX sockets only (on QNX linked with `-lsocket`), one request per "
               "connection, GET only, at most 8 event streams. It exists so a browser on the host can watch the target: QEMU "
               "forwards the port with `-netdev user,hostfwd=tcp::8080-:8080`.</Callout>\n\n")
    out.append("## GET /state\n\n```sh title=\"the latest frame\"\ncurl -s http://TARGET:8080/state\n```\n\n")
    out.append("## GET /events\n\n```sh title=\"watch the frames\"\ncurl -N http://TARGET:8080/events\n```\n\n")
    out.append("Each message is `data: {json}`, one frame of the drive. The fields:\n\n")
    out.append(f"<TypeTable type={{{json.dumps(tt)}}} />\n\n")
    out.append(f"```json title=\"a frame from the QNX run (first fields)\"\n{sample}\n```\n\n")
    out.append("## Replays\n\nThe same frames, recorded with `demo_drive -T`, make a trace (`drive_trace.jsonl`). The page plays "
               "one from `?trace=FILE`, or embedded by `tools/make_replay.py`. In a replay `?t=S` starts at S seconds, "
               "`?still` shows one frame, `?embed` hides the transport, and a parent page can drive it with "
               "`postMessage({type: \"twinlane\", cmd: \"seek\", t})`, as the [drive demo](/demo) does.\n")
    return "".join(out)


def write_reference(q):
    d = os.path.join(DOCS, "reference")
    write(os.path.join(d, "cli.mdx"), ref_cli())
    write(os.path.join(d, "service.mdx"), ref_service())
    write(os.path.join(d, "c-api.mdx"), ref_c_api())
    write(os.path.join(d, "protocol.mdx"), ref_protocol())
    write(os.path.join(d, "http.mdx"), ref_http(q))
    write(os.path.join(d, "meta.json"), json.dumps({"title": "Reference", "icon": "Code", "pages": ["cli", "service", "c-api", "protocol", "http"]}, indent=1) + "\n")


# ------------------------------------------------------------------- data

def all_results(run):
    """Every RESULT line of a run as numbers: compare_results' keys, plus each demo= line it leaves out."""
    def num(v):
        try:
            return float(v) if any(c in v for c in ".e") else int(v)
        except ValueError:
            return v
    r = {k: dict(v) for k, v in run["r"].items()}
    path = os.path.join(run["folder"], "results.txt")
    for line in open(path, errors="replace") if os.path.exists(path) else []:
        kv = dict(re.findall(r"(\w+)=(\S+)", line)) if line.startswith("RESULT ") else {}
        if "demo" in kv:
            r.setdefault(kv["demo"], kv)
    return {k: {kk: num(vv) for kk, vv in v.items()} for k, v in r.items()}


def data(q, lx, tests):
    d = q["r"]["drive"]
    ev = q["events"]
    rejects = [e for e in ev if e["kind"] == "reject"]
    adm = {n: (r, p) for n, r, p in q["admission"]}
    sh = re.search(r"([\d,]+) compared, ([\d.]+)% agree, (\d+) dropped", compare_cells(q, "Drive with perception 1.1.0 in shadow")[1])
    odd = re.search(r"(\d+) flagged, (\d+) held", compare_cells(q, "Drive with the operating-domain monitor")[1])
    health = next((e for e in ev if e["kind"] == "health" and "health check" in e["text"]), None)
    rb = next((e for e in ev if e["kind"] == "rollback"), None)
    lines = []
    for line in open(os.path.join(q["folder"], "lifecycle.txt"), errors="replace"):
        m = re.match(r"\s*\[PASS\] (.+?)\s+-> (\S+)$", line.rstrip())
        if m and m.group(2) != "success":
            lines.append([m.group(1), m.group(2)])
    checks = [l.strip()[7:] for l in open(os.path.join(q["folder"], "check_drive.txt")) if l.strip().startswith("[PASS]")]
    steps = re.findall(r"^(\S+) rc=(-?\d+)", open(os.path.join(q["folder"], "summary.txt")).read(), re.M)
    k = q["kernel"]
    moments = []
    fb = q["brake"]
    if fb:
        moments.append({"t": round(max(0, fb["t"] - 0.6), 2), "kind": "brake", "title": "Emergency brake",
                        "text": f"A pedestrian {fb['m']:.0f} m ahead at {fb['kmh']:.0f} km/h, the co-pilot at {fb['cpu']:.0f}% of its CPU: "
                                f"perception says BRAKE, every answer inside 10 ms."})
    for e in ev:
        tx = e["text"]
        if e["kind"] == "reject":
            m = re.search(r"refused (\S+) \S+ at (\w+): (\w+) \((.*)\)", tx)
            moments.append({"t": e["t"] - 0.3, "kind": "reject", "title": f"Refused: {m.group(3) if m else 'forged package'}",
                            "text": (m.group(4)[0].upper() + m.group(4)[1:] + ". The car keeps the model it has.") if m else tx})
        elif e["kind"] == "upgrade":
            moments.append({"t": e["t"] - 0.3, "kind": "upgrade", "title": "Signed upgrade",
                            "text": "Planner 1.1.0's signature and hashes check out: it becomes active while the car drives."})
        elif e["kind"] == "rollback":
            moments.append({"t": e["t"] - 0.6, "kind": "rollback", "title": "Rollback",
                            "text": "A health check of the new planner fails (injected): it goes back to the approved last-known-good."})
        elif tx.startswith("sensor blinded"):
            moments.append({"t": e["t"] - 0.3, "kind": "fault", "title": "Sensor blinded",
                            "text": "75% of the beams drop out (injected): perception reports a sensor fault and the car makes a minimal-risk stop."})
        elif tx.startswith("crash test"):
            moments.append({"t": e["t"] - 0.6, "kind": "crash", "title": "The software is killed",
                            "text": f"SIGKILL to the whole service, 38 s in. The supervisor restarts it; perception answers again {float(d.get('outage_ms', 0)):.1f} ms later."})
    return {
        "repo": REPO_URL,
        "r": all_results(q),
        "rl": all_results(lx),
        "run": {"name": q["name"], "target": q["target"], "accel": q["accel"], "date": "14 Dec 2026",
                "steps_ok": q["steps_ok"], "steps": q["steps"], "checks_ok": q["checks_ok"], "checks": q["checks"]},
        "drive": {"n": int(float(d["perception_n"])), "misses": int(float(d["misses"])), "p50": float(d["p50_us"]) / 1000,
                  "p99": float(d["p99_us"]) / 1000, "max": float(d["max_us"]) / 1000, "outage": float(d.get("outage_ms", 0)),
                  "unavail": int(float(d.get("unavail", 0))), "plans": int(float(d.get("plans", 0))), "collisions": int(float(d.get("collisions", 0)))},
        "linux": {"p99": num(lx, "drive", "p99_us", 0) / 1000, "outage": num(lx, "drive", "outage_ms", 0),
                  "budget": num(lx, "budget", "hogs_pct", 0), "death": num(lx, "death", "notice_ms", 0),
                  "hang": num(lx, "restart", "hang_ms", 0), "served": lx["served_prio"], "misses": num(lx, "drive", "misses", 0)},
        "qnx": {"budget": num(q, "budget", "hogs_pct", 0), "death": num(q, "death", "notice_ms", 0), "hang": num(q, "restart", "hang_ms", 0),
                "served": q["served_prio"], "client": q["client_prio"], "preempted": int(num(q, "kernel_trace", "preempted", 0)),
                "safety_jobs": int(num(q, "kernel_trace", "safety_jobs", 0)), "qm_cpu0": k.get(0, {}).get("QM workers", 0),
                "qm_cpu1": k.get(1, {}).get("QM workers", 0), "blocked_p99": num(q, "kernel_trace", "blocked_p99_us", 0)},
        "lifecycle": {"rejects": len(rejects), "codes": [re.search(r": (\w+) \(", e["text"]).group(1) for e in rejects if re.search(r": (\w+) \(", e["text"])],
                      "adm11": adm.get("perception 1.1.0", ("", ""))[1], "admxl": adm.get("perception-xl 1.0.0", ("", ""))[1],
                      "shadow_n": sh.group(1) if sh else "", "shadow_agree": sh.group(2) if sh else "", "shadow_dropped": sh.group(3) if sh else "",
                      "odd_flagged": odd.group(1) if odd else "", "odd_held": odd.group(2) if odd else "",
                      "health_t": health["t"] if health else None, "rollback_t": rb["t"] if rb else None, "lines": lines[:7]},
        "checks": checks,
        "steps": [[n, int(rc)] for n, rc in steps],
        "moments": sorted(moments, key=lambda m: m["t"]),
        "brake": {k: round(v, 2) if isinstance(v, float) else v for k, v in (q["brake"] or {}).items()},
        "tests": tests,
        "compare": [[c.strip() for c in l.strip().strip("|").split("|")] for l in q["compare"].splitlines()
                    if l.startswith("|") and not l.startswith("|---") and not l.startswith("| |")],
        "charts": {"latency": latency_chart(q, 1100, 380), "drive": drive_chart(q, 1100, 320), "cpu": cpu_bars(q, 520),
                   "cpuSmall": cpu_bars(q, 380),
                   "scorecard": scorecard_chart(q, lx, 1100, 44)},
        "story": {"oneLane": ill.one_lane(), "twoLanes": ill.two_lanes(), "crash": ill.crash(outage=f"{float(d.get('outage_ms', 0)):.1f} ms"),
                  "signed": ill.signed(), "sees": ill.sees()},
    }


def test_counts(path):
    if not path or not os.path.exists(path):
        return {}
    t = open(path, errors="replace").read()
    unit = sum(int(a) for a in re.findall(r"^\w+: (\d+) passed, 0 failed$", t, re.M))
    return {"unit": unit} if unit else {}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--results", required=True)
    ap.add_argument("--linux", default=os.path.join(ROOT, "results", "linux-20261213"))
    ap.add_argument("--test-log", help="output of make test, for the test counts")
    ap.add_argument("--build", action="store_true", help="then npm install and next build into site/out")
    a = ap.parse_args()
    q, lx = load_run(a.results), load_run(a.linux)
    clean()
    for d in GEN_PUB:
        os.makedirs(os.path.join(PUB, d), exist_ok=True)
    for name, folder, label in (("qnx", a.results, "Replay of the QNX OS 8.0 run, 14 Dec 2026"),
                                ("linux", a.linux, "Replay of the Linux run, same code, 13 Dec 2026")):
        os.makedirs(os.path.join(PUB, "replay", name), exist_ok=True)
        subprocess.run([sys.executable, os.path.join(ROOT, "tools", "make_replay.py"), os.path.join(folder, "drive_trace.jsonl"),
                        os.path.join(PUB, "replay", name, "index.html"), "--label", label], check=True, stdout=subprocess.DEVNULL)
    for f in sorted(os.listdir(os.path.join(ROOT, "docs", "gallery"))):
        shutil.copy(os.path.join(ROOT, "docs", "gallery", f), os.path.join(PUB, "gallery", f))
    for f in sorted(os.listdir(os.path.join(ROOT, "docs", "img", "story"))):
        shutil.copy(os.path.join(ROOT, "docs", "img", "story", f), os.path.join(PUB, "story", f))
    for f in ("twinlane-card.png", "twinlane-thumb.png", "twinlane-logo-dark-1200.png", "twinlane-mark-512.png"):
        shutil.copy(os.path.join(ROOT, "docs", "brand", f), os.path.join(PUB, "brand", f))
    shutil.copy(os.path.join(ROOT, "docs", "brand", "twinlane-mark.svg"), os.path.join(PUB, "favicon.svg"))
    for f in RESULT_FILES:
        p = os.path.join(a.results, f)
        if os.path.exists(p):
            shutil.copy(p, os.path.join(PUB, "results", f))
    carry_docs()
    write_reference(q)
    blob = json.dumps(data(q, lx, test_counts(a.test_log)), indent=None)
    write(os.path.join(SITE, "lib", "gen", "data.ts"),
          "// Generated by tools/make_site.py from the results folders. Do not edit.\nexport const D = " + blob + ";\nexport default D;\n")
    print(f"make_site: lib/gen/data.ts ({len(blob) // 1024} KB), {len(CARRIED)} carried docs, 5 reference pages, replays, pictures, results")
    if a.build:
        env = dict(os.environ, NEXT_TELEMETRY_DISABLED="1")
        subprocess.run(["npm", "install", "--no-audit", "--no-fund"], cwd=SITE, check=True, env=env)
        subprocess.run(["npm", "run", "build"], cwd=SITE, check=True, env=env)
        print("make_site: site/out is ready to publish")


if __name__ == "__main__":
    main()
