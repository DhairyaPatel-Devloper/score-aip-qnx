# Context for contributors and coding agents

Read this first; it points to everything else.

## What this is

score-aip implements the model execution and model lifecycle parts of the
Eclipse S-CORE AI Platform as a QNX OS 8.0 resource manager
(`/dev/score/aip`), with a Linux build of the same core for development and
CI. Hackathon entry, category Automotive & Mobility; team Dhairya Patel and
Harsh Bhanushali. v0.2 was merged into `main` from PR #57; new work goes on a branch with its own PR.

## Map

| Want to | Go to |
|---|---|
| Understand the design | `docs/ARCHITECTURE.md` |
| See what S-CORE asks and where it is done | `docs/SPEC_MAPPING.md` |
| Build and run on QNX | `docs/RUNBOOK_QNX.md`, `scripts/qnx_run.sh` |
| Learn the API by doing | `docs/CODELAB.md` |
| Know a file format | `docs/FORMATS.md` |
| See the numbers | `docs/RESULTS.md`, `results/`, `tools/compare_results.py` |
| Prove a QNX property on a target | `demo_priority` (inheritance), `demo_budget` (sporadic budget), `cat /dev/score/status` (`PRIO`, `FROM`, `CPU s`) |
| Know what is protected | `SECURITY.md` |
| Cut a release, bump the version | `docs/RELEASING.md`, `include/scoreai_version.h`, `tools/check_version.sh` |
| See why the service died | `scoreai status` ("Last crash"), `scoreai blackbox`, `/tmp/scoreai-postmortem-<pid>.txt` |

## Rules of the code

- `core/` and `backends/` are OS-independent C11 with POSIX; no allocation in
  a runtime's `invoke()`. `os/qnx/` and `os/linux/` hold everything else.
- Only the thread that owns a job replies to its rcvid; jobs leave the active
  list before their reply (`docs/ARCHITECTURE.md`, "Two rules").
- Requests are read with `resmgr_msgread()` into our own memory; never write
  into the overlaid devctl buffer.
- Every new QNX call must compile in `make qnx-check`; add its prototype to
  `tests/qnx_sysroot/` from the QNX documentation, not from memory.
- `make test`, `make sanitize`, `make tsan` and `make qnx-check` must pass;
  GitHub Actions runs all four.
- Packages are signed with the development key in `models/keys/` (never
  committed); `tools/build_models.sh` rebuilds them.
- The version lives only in `include/scoreai_version.h`. A wire change bumps
  `AIP_PROTO_VERSION` too, and the changelog's `[Unreleased]` section says so.
- New privileged work in the QNX service goes before `lockdown()` in
  `main()`; after it, the 30 abilities listed there are gone for good.

## Commits

Logical commits, one self-contained change each, authored by the person
making them, with a subject line and a short body explaining why.
