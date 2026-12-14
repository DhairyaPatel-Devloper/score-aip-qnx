# Context for contributors and coding agents

Read this first; it points to everything else.

## What this is

score-aip implements the model execution and model lifecycle parts of the
Eclipse S-CORE AI Platform as a QNX OS 8.0 resource manager
(`/dev/score/aip`), with a Linux build of the same core for development and
CI. Hackathon entry, category Automotive & Mobility; team Dhairya Patel and
Harsh Bhanushali. `main` holds every release (PRs #61 to #81 merged in order
on 14 Dec; since then each patch release is merged once its CI passes). From 0.6.0 the work ships as patch releases (0.6.1,
0.6.2, ...) that keep protocol 5, one branch and one pull request each
(`harsh/v0.6.x`), each based on the one before; the team decides when to
merge and when the minor number changes (`docs/RELEASING.md`,
`docs/SUBMISSION.md`).

## Map

| Want to | Go to |
|---|---|
| Understand the design | `docs/ARCHITECTURE.md` |
| See what S-CORE asks and where it is done | `docs/SPEC_MAPPING.md` |
| Build and run on QNX | `docs/RUNBOOK_QNX.md`, `scripts/qnx_run.sh` |
| Learn the API by doing | `docs/CODELAB.md` (`make codelab-check` runs it as written; `tools/codelab_to_claat.py` writes the QNX codelabs copy) |
| Know a file format | `docs/FORMATS.md` |
| See the numbers | `docs/RESULTS.md`, `results/`, `tools/compare_results.py` |
| Prove a QNX property on a target | `demo_priority` (inheritance), `demo_budget` (sporadic budget), `cat /dev/score/status` (`PRIO`, `FROM`, `CPU s`) |
| Know what is protected | `SECURITY.md` |
| Cut a release, bump the version | `docs/RELEASING.md`, `include/scoreai_version.h`, `tools/check_version.sh`, `tools/release_dry_run.sh` (rehearses a tag) |
| See why the service died | `scoreai status` ("Last crash"), `scoreai blackbox`, `scoreai-postmortem-<pid>.txt` in `$SCOREAI_POSTMORTEM_DIR` (default `/tmp`) |
| Time restarts, or a crash storm | `tools/measure_restart.sh`, `results/linux-20261213/storm-0.6.6.txt` |
| Know every command | `scoreai help`, `score-aip -h` (with the environment it reads) |
| Run ONNX models | `backends/backend_onnx.c` (QM only), `SCOREAI_ORT_LIB`, `models/packages/perception-onnx-1.1.0`; tests against `tests/fake_ort.c`, a stand-in library (`tests/e2e_onnx.sh`); against the real one: `tests/ort_real.sh`, `demo_onnx`, `.github/workflows/onnx-check.yml` (run on request) |
| Change what CI installs | `scripts/ci_tools.sh` (a down package source of the runner image does not fail the job) |
| Free space on a target | `scoreai pkg remove`, `aip_pkg_remove()` (refuses the active version and the rollback target; keeps the removed version's hash) |
| The Twinlane brand (product name; the code stays score-aip) | `docs/BRAND.md`, `tools/make_brand.py`, `docs/brand/` (logo, mark, card, thumbnail), the dashboard header, `video/frames/make_frames.py` |
| Run one demo by hand on Linux | `scripts/run_demo.sh <demo>` (a private service with `-K models/trust`, `models/deploy.conf` and the packages; `tests/test_run_demo.sh`); a bare service says it trusts no key |
| Try a new model version on live requests | `scoreai pkg shadow <name> <version>`, `shadow_frames=N` in `deploy.conf`, shadow mode in `core/aip_core.c` (`shadow_*`), `demo_drive -S 1.1.0` |
| Show the project to a judge, or record the video | `docs/JUDGES.md` (each criterion and its evidence), `docs/VIDEO_SCRIPT.md` (the storyboard), `tools/video_numbers.py` (its numbers from a results folder), `docs/DEVPOST.md` |

## Rules of the code

- `core/` and `backends/` are OS-independent C11 with POSIX; no allocation in
  a runtime's `invoke()`. `os/qnx/` and `os/linux/` hold everything else.
- Only the thread that owns a job replies to its rcvid; jobs leave the active
  list before their reply (`docs/ARCHITECTURE.md`, "Two rules").
- Requests are read with `resmgr_msgread()` into our own memory; never write
  into the overlaid devctl buffer.
- Every new QNX call must compile in `make qnx-check`; add its prototype to
  `tests/qnx_sysroot/` from the QNX documentation, not from memory.
- `make test`, `make sanitize`, `make tsan`, `make qnx-check` and
  `make codelab-check` must pass; GitHub Actions runs all five, and
  rehearses the release (`tools/release_dry_run.sh`) on every push.
  `make test` also checks every link, anchor and path the docs name
  (`tools/check_links.py`): a renamed file breaks the build until the docs
  follow.
- A test is seen failing before its fix. This checkout has git-ignored
  files a fresh one lacks (the signing keys), so before pushing a release,
  `tools/release_dry_run.sh -t <tag> HEAD` runs the suite in a clean
  worktree.
- Packages are signed with the development key in `models/keys/` (never
  committed). `tools/build_models.sh` makes a new key and re-signs every
  package; to add one package, run its `tools/aipkg.py build` line alone
  with `--key models/keys/dev.key`.
- A runtime that allocates inside `invoke()` or runs code we cannot bound
  sets `qm_only`; the core keeps it out of the safety domain. A runtime
  that opens a library does it when `version()` is first called, which the
  QNX service does before `lockdown()`. `make test` uses a stand-in ONNX
  Runtime; a result that needs the real one comes from `tests/ort_real.sh`
  (the onnx-check workflow, run on request) and says so.
- The version lives only in `include/scoreai_version.h`. A wire change bumps
  `AIP_PROTO_VERSION` too, and the changelog's `[Unreleased]` section says so.
- New privileged work in the QNX service goes before `lockdown()` in
  `main()`; after it, the 30 abilities listed there are gone for good. With
  `-X` the service also loses every way to new code (QNX: `prot_exec`,
  `prot_write_and_exec`; Linux: a seccomp filter), so anything that maps
  code, such as a runtime's library, must happen before that point too.

## Commits

Logical commits, one self-contained change each, authored by the person
making them, with a subject line and a short body explaining why.
