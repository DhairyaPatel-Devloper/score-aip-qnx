# Releasing score-aip

score-aip uses [Semantic Versioning](https://semver.org/spec/v2.0.0.html).
The version lives in one file, `include/scoreai_version.h`. The service, the
client library, the CLI, `make dist`, the release workflow and
`tools/check_version.sh` all read it from there.

## Releases so far

| Version | Date | Protocol | What it brought |
|---|---|---|---|
| [0.6.25](CHANGELOG.md#0625---2026-12-15) | 2026-12-15 | 5 | Everything a judge reads explains before it claims: a real moment from the QNX drive first, `docs/EXPLAIN.md`, a judges' page for one minute and two, an explanation-first storyboard, and fifteen gallery pictures with proof it runs on QNX and the kernel's own record |
| [0.6.24](CHANGELOG.md#0624---2026-12-15) | 2026-12-15 | 5 | The site is built in CI on every change to it; the Devpost text leads with the clean QNX run's results; the drive demo's moments in the brand's colours |
| [0.6.23](CHANGELOG.md#0623---2026-12-15) | 2026-12-15 | 5 | The first full QNX run committed (26 of 26 steps), `./twinlane` runs it in one command, a docs site whose home page is the landing page, a dashboard of numbers and a real car, twelve gallery pictures |
| [0.6.22](CHANGELOG.md#0622---2026-12-14) | 2026-12-14 | 5 | The product gets its name and look, Twinlane: a logo, a link card, the Devpost thumbnail, the dashboard header, the video frames; the code stays score-aip |
| [0.6.21](CHANGELOG.md#0621---2026-12-14) | 2026-12-14 | 5 | Fixes from Dhairya's bug list: the QNX build error in the server (a missing `<sys/trace.h>`), a service without a trusted key now says so, demos run by hand say what to set up, `scripts/run_demo.sh` |
| [0.6.20](CHANGELOG.md#0620---2026-12-14) | 2026-12-14 | 5 | Every release merged into main; the QNX run writes the video storyboard with its own numbers, and `scripts/qnx_run.sh results` redoes its host-side steps without QNX |
| [0.6.19](CHANGELOG.md#0619---2026-12-14) | 2026-12-14 | 5 | The dashboard shows a shadow's comparison live; the docs say up front how small the co-pilot model is; the storyboard counts its diagram frames from the files |
| [0.6.18](CHANGELOG.md#0618---2026-12-14) | 2026-12-14 | 5 | Shadow mode: a new model version runs on copies of live requests, never answers, and is compared with the active one; a deployment rule can hold its activation until it has been compared on N frames |
| [0.6.17](CHANGELOG.md#0617---2026-12-14) | 2026-12-14 | 5 | A page for judges, a sourced case for why it matters, and a video storyboard filled from the run's numbers, with diagram frames |
| [0.6.16](CHANGELOG.md#0616---2026-12-14) | 2026-12-14 | 5 | The run stopped at its deadline would have taken 48 minutes, measured (0.6.15 said hours); a second real-library run, 11 of 11 |
| [0.6.15](CHANGELOG.md#0615---2026-12-14) | 2026-12-14 | 5 | The real ONNX Runtime 1.29.1 runs the adapter in CI on request: 10 of 10, the same class as the built-in runtime for 64 of 64 test vectors; the warm-up moved out of the core lock |
| [0.6.14](CHANGELOG.md#0614---2026-12-14) | 2026-12-14 | 5 | The QNX run's doctor compiles the newest code against the real SDP first, each part with a switch that builds without it (`NOCODE=0`, `BACKENDS=...`) |
| [0.6.13](CHANGELOG.md#0613---2026-12-14) | 2026-12-14 | 5 | ONNX models with a dynamic batch dimension load (served as a batch of one); the Devpost text and the safety case say what has shipped |
| [0.6.12](CHANGELOG.md#0612---2026-12-13) | 2026-12-13 | 5 | Audited and measured: the runtimes and the 0.6.9 to 0.6.11 code through three analysers, what `-X` costs a request, `-X` tests that skip without seccomp, `pkg remove` says what it freed |
| [0.6.11](CHANGELOG.md#0611---2026-12-13) | 2026-12-13 | 5 | No new code once serving (`-X`): QNX denies `prot_exec` and `prot_write_and_exec`, Linux uses seccomp, CI tests it; an isolated check in the QNX run |
| [0.6.10](CHANGELOG.md#0610---2026-12-13) | 2026-12-13 | 5 | Free space on a small target without losing the way back: `scoreai pkg remove` (upstream finding F6), codelab step 16 |
| [0.6.9](CHANGELOG.md#069---2026-12-13) | 2026-12-13 | 5 | ONNX models through ONNX Runtime, kept in the QM lane; a down package source of the CI runner no longer fails the build; the roadmap matches what shipped |
| [0.6.8](CHANGELOG.md#068---2026-12-13) | 2026-12-13 | 5 | The steps after the QNX run and at release time refuse mistakes; the release rehearsed on every push |
| [0.6.7](CHANGELOG.md#067---2026-12-13) | 2026-12-13 | 5 | Hostile inputs reach a real model and its monitor (100,000, clean under ASan + UBSan); the monitor parser fuzzed; links and paths in the docs checked |
| [0.6.6](CHANGELOG.md#066---2026-12-13) | 2026-12-13 | 5 | A crash storm is slowed down; the release workflow rehearsed for every tag; the SIGCHLD wait checked against the QNX 8.0 pages |
| [0.6.5](CHANGELOG.md#065---2026-12-13) | 2026-12-13 | 5 | The demo, the codelab and the tests wait instead of guessing and leave nothing behind; the QNX codelabs version generated from the checked one |
| [0.6.4](CHANGELOG.md#064---2026-12-13) | 2026-12-13 | 5 | A start-up hang is caught; `wait` says why it cannot use a service; domain events in the black box; `scoreai help` |
| [0.6.3](CHANGELOG.md#063---2026-12-13) | 2026-12-13 | 5 | The codelab runs in CI as written; crashes restarted in about 5 ms however soon they come; an orderly stop is not a crash |
| [0.6.2](CHANGELOG.md#062---2026-12-13) | 2026-12-13 | 5 | perception 1.1.0 trained down to standstill, shipped signed with a rollback |
| [0.6.1](CHANGELOG.md#061---2026-12-13) | 2026-12-13 | 5 | The monitor checked at verification and timed in the admission; `aipkg domain` |
| [0.6.0](CHANGELOG.md#060---2026-12-13) | 2026-12-13 | 5 | Operating-domain monitor signed in the package, `SCOREAI_F_IN_DOMAIN`, the drive acts on it, QNX run preflight |
| [0.5.0](CHANGELOG.md#050---2026-12-13) | 2026-12-13 | 4 | Timing admission, death notice, package detail |
| [0.4.0](CHANGELOG.md#040---2026-12-13) | 2026-12-13 | 3 | Hang recovery (heartbeat), the kernel's own record, audit |
| [0.3.0](CHANGELOG.md#030---2026-12-13) | 2026-12-13 | 3 | Crash recovery, black box, the safety-lane gate, ability lockdown, async LLM by pulse, CPU pinning, version handshake |
| [0.2.0](CHANGELOG.md#020---2026-12-13) | 2026-12-13 | 2 | The S-CORE AI Platform rewrite: signed packages and lifecycle, criticality domains, sporadic QM workers, real models, the drive demo |
| [0.1.0](CHANGELOG.md#010---2026-12-12) | 2026-12-12 | none | Build Day: first resource manager, deadline cancellation, sealed shared memory |

## Which number to bump

Before 1.0.0:

- **MINOR** (0.3.0 to 0.4.0) for new features, and for any change to the
  wire protocol. A protocol change also bumps `AIP_PROTO_VERSION` in
  `include/aip_proto.h`. Clients and services of different protocols refuse
  each other at connect with `SCOREAI_EVERSION`, so say so in the
  changelog's upgrade notes.
- **PATCH** (0.3.0 to 0.3.1) for fixes and improvements that keep the
  protocol and the API. From 0.6.0 the team works in patch releases
  (0.6.1, 0.6.2, ...): each adds tested improvements without changing
  protocol 5, so any 0.6.x client and service work together. The minor
  and major numbers change only when the team decides.

From 1.0.0 the public API (`include/scoreai.h`) and the protocol follow the
usual rules: breaking either one is a MAJOR release.

Between releases the version may carry a pre-release suffix
(`0.4.0-dev`). `check_version.sh` then accepts an `[Unreleased]` changelog
section instead of a dated one.

## Steps

1. **On the release branch**, set the version in
   `include/scoreai_version.h` (string and numbers). If the wire format
   changed, bump `AIP_PROTO_VERSION`.
2. **Changelog**: move the `[Unreleased]` items into
   `## [X.Y.Z] - YYYY-MM-DD`. Open the section with a measured
   "Better than X.Y.Z" table (old against new), and include upgrade notes if
   anything breaks. Add the compare link at the bottom. Leave an empty
   `[Unreleased]` section on top.
3. **Linux checks**, all green:
   `make test && make sanitize && make tsan && make qnx-check`.
   `make test` includes `tools/check_version.sh`.
4. **QNX checks** on QEMU (needs the SDP): `scripts/qnx_run.sh all`, then
   `python3 tools/compare_results.py results/linux-<date> results/qnx-<date>/ --write docs/RESULTS.md`.
   Commit `results/qnx-*` and `docs/RESULTS.md`.
5. **Merge** the release PR into `main` with a merge commit.
6. **Tag** the merge commit and push the tag. Rehearse first:
   `tools/release_dry_run.sh vX.Y.Z <commit>` runs the workflow's build,
   version check, tarballs and release notes in a throwaway worktree (`-t`
   adds `make test`) and says `ready` or which step would fail.
   ```sh
   tools/release_dry_run.sh vX.Y.Z <merge commit>
   git tag -a vX.Y.Z -m "score-aip X.Y.Z" <merge commit>
   git push origin vX.Y.Z
   ```
   The `release` workflow builds, runs `make test`, checks that the tag, the
   header, the changelog and the binaries agree, and publishes the GitHub
   release. It takes the notes from the changelog section and attaches the
   source tarball, the Linux x86_64 tarball and `SHA256SUMS`. To publish an
   existing tag again, run the workflow by hand (`workflow_dispatch`) with
   the tag.
7. **QNX binaries** (needs the SDP):
   ```sh
   source ~/qnx800/qnxsdp-env.sh
   make qnx && make dist TARGET=qnx
   gh release upload vX.Y.Z build/dist/score-aip-qnx-X.Y.Z-qnx-x86_64.tar.gz
   ```
   Then append that tarball's line to the release's `SHA256SUMS`.
8. **Afterwards**: Notion status, `docs/CONTEXT.md`, and the Devpost text
   if the release changes what the demo shows.

## What a release contains

| File | Contents |
|---|---|
| `score-aip-qnx-X.Y.Z-src.tar.gz` | The tagged source (`git archive`) |
| `score-aip-qnx-X.Y.Z-linux-x86_64.tar.gz` | `score-aip`, `scoreai`, every demo, `libscoreai.a`, the headers, the signed model packages, `deploy.conf`, the public key, README, LICENSE, changelog |
| `score-aip-qnx-X.Y.Z-qnx-x86_64.tar.gz` | The same, built with qcc for QNX 8.0 (attached by hand) |
| `score-aip-qnx-X.Y.Z-SHA256SUMS` | SHA-256 of each tarball |

The development signing key (`models/keys/`) is never part of a release or
of the repository. Only its public half, `models/trust/dev.pub`, ships.
