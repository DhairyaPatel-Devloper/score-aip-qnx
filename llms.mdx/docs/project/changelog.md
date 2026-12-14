# Changelog (/docs/project/changelog)

All notable changes to score-aip-qnx. The format follows
[Keep a Changelog 1.1.0](https://keepachangelog.com/en/1.1.0/) and versions
follow [Semantic Versioning 2.0.0](https://semver.org/spec/v2.0.0.html).

The version lives in one place, `include/scoreai_version.h`;
[RELEASING.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/RELEASING.md) says how a release is cut. Before 1.0.0 a minor
release may change the wire protocol, so every release says which protocol it
speaks. A client and a service that speak different protocols refuse each
other at connect (`SCOREAI_EVERSION`, from 0.3.0 on).

## Unreleased [#unreleased]

## 0.6.25 - 2026-12-15 [#0625---2026-12-15]

Protocol 5, unchanged; no code in the service changed. Theme: everything a
judge reads explains before it claims, in the order the research on past
QNX hackathon winners points to: a real moment from the QNX drive, what
Twinlane is, proof that it runs on QNX, then why QNX. Every number comes
from `results/qnx-20261214-2025`, the QNX run of release 0.6.24 (merged from
main): 2,098 brake answers, none late, and back 49 ms after the SIGKILL.
Branch `harsh/v0.6.25`.

### Added [#added]

- `docs/EXPLAIN.md`: how to explain Twinlane to someone who knows nothing.
  A 20-second setup with the real moment from the QNX drive, the two lanes
  in one picture, the dashboard point by point, what happens when things
  break, why it is strict on purpose, why QNX in one sentence each, and the
  words to use and avoid. The site carries it as "Explain it to anyone".
- Gallery: three new pictures. The first is the dashboard served by QNX at
  the drive's first emergency brake (61 km/h, a pedestrian 31 m ahead, the
  co-pilot at 99% of its CPU). "Proof it runs on QNX OS 8.0" shows lines
  from the run's own files, from `uname -a` and `qcc` to the priority each
  request ran at. "QNX's own record" draws the tracelogger timeline in
  Twinlane's colours, with 0 of 100 brake requests preempted.
- `docs/brand/twinlane-youtube.png` (1280 x 720), the film's thumbnail, and
  `make_gallery.py --frames`, which draws the film's diagram frames.
- `twinlane.first_brake()`: the drive's first emergency brake, read from the
  trace, so the README, the gallery, the site and the film open on the same
  moment.

### Changed [#changed]

- README: the cover is the moment; then the pedestrian at 61 km/h, an honest
  note on what is simulated, "The idea in one picture" and "How to read the
  dashboard".
- Devpost text, rewritten: tagline and pitch, the problem in one line, what
  the research says, who it is for, what it does lane by lane, a "Why QNX,
  and not Linux" table, how the entry meets each criterion and both bonus
  prizes, the evidence of QNX use file by file, and the try-it-out links and
  codelab URL for their form fields. Captions for all fifteen pictures.
- `docs/JUDGES.md`: one minute, two minutes, a map from each criterion to
  its evidence, an honest status table and the questions a judge may have.
  The shadow figures are the QNX run's (1,851 scans, 87.6%).
- The video storyboard explains first: the first BRAKE, what Twinlane is by
  0:20, the problem, proof it runs on QNX, how to read the dashboard, then
  why QNX in three steps, each against the same code on Linux.
  `tools/video_numbers.py` reads the new numbers from the run (the first
  BRAKE frame, the steps in `summary.txt`, the Linux reference's priority
  and budget), groups the scenes into YouTube chapters of 10 s or more, and
  writes a full YouTube page. The diagram frames are drawn in Twinlane's
  look and keep the bottom band clear for captions; the updates frame went
  with its scene.
- The gallery is renumbered into story order, fifteen pictures; the site's
  gallery, the brand page and the submission checklist follow.
- The site's landing page opens with "The brake never waits" and the moment
  from the run.

### Fixed [#fixed]

- The landing page's two buttons to the drive demo pointed at `/drive/`,
  which is not a page; they open `/demo`.
- A link to a picture in a docs page made Next prefetch it as a page and log
  a 404; it is a plain link now.

## 0.6.24 - 2026-12-15 [#0624---2026-12-15]

Protocol 5, unchanged; no code in the service changed. Theme: the site is
built in CI, and the Devpost text leads with what the QNX run proved.
Branch `harsh/v0.6.24`.

### Added [#added-1]

- `.github/workflows/site.yml`: generates the site from the newest QNX run
  with `tools/make_site.py`, builds it as static files, checks that the home
  page, the docs and the demo exist, and keeps the build as an artifact. It
  runs for changes to the site, the docs, the results, the headers and the
  tools the site reads.

### Changed [#changed-1]

- The Devpost text's "What it does" opens with the clean QNX run's results:
  26 of 26 steps, 0 of 2,092 brake answers late, served at priority 30, the
  LLM at its 20% budget beside a CPU hog, 0 of 100 brake requests preempted
  in the kernel trace. The sixth gallery caption and the shadow paragraph
  give the QNX drive's numbers (1,901 scans compared, 88.0% agreement)
  instead of the Linux run's.
- The drive demo page's list of moments takes Twinlane's colours instead of
  the React Bits default.
- README: the QNX run is `./twinlane test`. CI's build step names 595 unit
  checks.

### Verified [#verified]

- `make test`: all tests pass, 595 unit checks, `check_version` 0.6.24.
- The site builds, and the drive demo page opens with no error.

## 0.6.23 - 2026-12-15 [#0623---2026-12-15]

Protocol 5, unchanged. Theme: the first full run on QNX OS 8.0 in QEMU
(SDP 8.0, KVM) with every step passing, one command to run it, and a site
that explains it. Branch `harsh/v0.6.23`.

### Better than 0.6.22 [#better-than-0622]

| | 0.6.22 | 0.6.23 |
|---|---|---|
| Run it | several scripts, in the right order | `./twinlane`: QNX in QEMU, a QNX board over ssh, or Linux |
| The QNX run | not committed | `results/qnx-20261214-1801`, a clean build: 26 of 26 steps, 21 of 21 drive checks, 0 of 2,092 brake answers late |
| Read it | Markdown files in the repository | a docs site (Fumadocs) whose home page is the landing page: 35 pages, diagrams, every endpoint, the recorded drive replayed in the browser |
| The dashboard | paragraphs of text | numbers, a real car and obstacles, only the sensor beams that hit something, replay controls |
| The gallery | ten pictures | twelve, with every result on one chart, the story told in pictures anyone reads, a night-road look |

### Added [#added-2]

- `./twinlane`, one command: `qnx` (check the computer, make the QNX image if
  missing, build with `qcc`, boot QNX, start the service and the drive, open
  the dashboard served by QNX), `linux`, `install HOST` (a QNX board over
  ssh, `ARCH=aarch64le` for a Raspberry Pi), `test` (the full QNX run) and
  `check`. `scripts/qnx_run.sh` gains `demo`, `image` and `stage`, and
  `scripts/qnx_install.sh` copies and starts it on a board.
- The site (`site/`): Fumadocs on Next.js, exported as static files and
  written by `tools/make_site.py` from the repository. The landing page is
  its home; `/demo` replays the QNX and the Linux drive with their moments;
  `/gallery` shows the twelve pictures. The docs: an introduction, the
  problem, try it, why QNX, seven pages on how it works with sequence, flow
  and state diagrams, four results pages, the guides, the reference (CLI,
  service, C API, protocol, HTTP endpoints with every field of a frame) and
  every project document. Search, llms.txt, a preview image per page.
- The dashboard: a header with the operating system, a road view with the
  car (brake lights on BRAKE) and its obstacle, number tiles, chips that
  explain themselves, and in a replay a transport bar (play, 5 s jumps,
  speeds, a scrubber, keys), `?t=`, `?still`, `?embed` and a `postMessage`
  API so another page can drive it. Its fonts are inside the page.
- `tools/illustrations.py`: the story in five pictures (one lane, two lanes,
  a crash, a signed model, what the model sees), used by the gallery, the
  site and the docs.
- A scorecard chart: every result of the run against its limit, QNX in road
  paint, Linux as a grey tick.
- `tools/check_codelab.py`: a step can name lines a slower machine may not
  reach (`optional N`), so the codelab check passes on slow CI runners.

### Changed [#changed-2]

- The brand, Twinlane 2: two lanes in road paint, the safety lane yellow;
  Barlow Condensed for display type; docs/BRAND.md rewritten.
- The gallery: twelve pictures drawn from the QNX run, on one night scene.
- `demo_mixed` judges deadline misses by whether the run had real-time
  priority: with it, any miss fails; without it (a CI runner), more than 2%
  fails (`demo/demo_verdict.h`, tested).
- README and the Devpost text: the one command, the site, the gallery and
  its captions; docs/RESULTS.md describes the committed QNX run and where
  each run really ran.

### Fixed [#fixed-1]

- **Nothing could reach the service on QNX.** The QNX client transport had no
  devctl for the version handshake (`AIP_C_HELLO`, protocol 3 on), so every
  client failed it before sending it and reported "client and service speak
  different protocol versions". `dcmd_of()` now maps it like every other
  command.
- **The QNX run never installed perception.** `scripts/guest/run_all.sh` now
  installs `perception-1.0.0` after `demo_lifecycle`, as `scripts/run_demo.sh`
  does, so `demo_shm`, `demo_stress`, `demo_mixed` and the perception half of
  `demo_deadline` run.
- **A second QNX run failed on the first run's leftovers.** The QEMU image
  keeps `/data` between boots: the store still held the last run's packages
  (`IDENTITY_CONFLICT`), and with the refused 33 MB perception-xl in a 60 MB
  qnx6 partition another copy could not be staged (`STORAGE_ERROR`). Every run
  now starts from an empty store and syncs after removing it, since qnx6
  reuses freed blocks only after its next snapshot.
- **The live demo's signed upgrade failed after a run.** `live.sh` kept the
  store too, so after `scripts/qnx_run.sh all`, or when run a second time, the
  drive's upgrade to perception 1.1.0 found it installed already, and copying
  the packages over the old copies filled the 60 MB partition (`No space left
  on device`, then `HASH_MISMATCH` on the half-copied packages). It now stops
  the old demo and service and removes the old store and package copies before
  copying, so running it again also restarts the drive at 0 s.
- **The commands the live demo suggests were not found.** `sh /mnt/live.sh`
  put `/data/bin` on PATH and the payload's libraries on LD_LIBRARY_PATH in
  its own shell only, so `scoreai status`, `scoreai crash` (the storyboard's
  second crash take) and the other commands it lists failed in the QNX shell
  with `cannot execute`. The live line now sources it, `. /mnt/live.sh`, so
  the shell keeps both.
- **The QNX build kept stale objects.** qcc ignores `-MMD -MP` and writes no
  dependency file, so on QNX a changed header rebuilt nothing: after 0.6.22
  the service and the CLI still said 0.6.21. The QNX build now passes them to
  the preprocessor (`-Wp,-MMD,...`), so header changes rebuild what uses them.
- **The live dashboard was not reachable from the host.** `qnx_run.sh` gave
  QEMU an e1000 network card, but the `mkqnximage` QEMU image has only the
  virtio driver (`devs-vtnet_pci.so`), so QNX had no network interface and
  the port forward to 8080 led nowhere. QEMU now gets a virtio-net card.
- **`scripts/qnx_run.sh test` hung after the run.** It killed the console
  feeder but not the `sleep` it was running, which kept the fifo open, so the
  wait for QEMU lasted up to `TIMEOUT_S`. It now stops every process the run
  started.
- **The drive's crash test could count one deadline miss.** The frame on which
  the client reconnects after the kill also restores its perception session;
  on QNX in QEMU that sometimes used up the frame's 10 ms, and the failed frame
  was counted as a miss (3 of 6 runs, always at 38.1 s). A failed frame before
  the first good answer after an outage now counts as part of the outage (a
  fail-safe frame), so the outage time and its fail-safe frames say what
  happened, and misses count only a running service that answered late.

### Verified [#verified-1]

- The QNX run on QNX OS 8.0 in QEMU with KVM, 2 vCPUs, from a clean build
  of 0.6.22 (`results/qnx-20261214-1801`): 26 of 26 steps rc=0, 21 of 21
  drive checks, 0 of 2,092 brake answers late (p99 0.720 ms, worst 1.581
  ms), served at priority 30 for a priority-30 client, the LLM at 19.6% of a
  core beside the hogs (budget 20%), back 167 ms after SIGKILL with the
  fail-safe running and 0 collisions, 0 of 100 brake requests preempted in
  the kernel trace. The site, the gallery and the docs read this run.
- `make test` on Linux: all tests pass, 595 unit checks, including
  `check_version` for 0.6.23, the codelab check and the storyboard check.
- The site builds as static files with no errors, and each of its 38
  pages opens in a headless browser with no page or console error.
- `./twinlane linux` served the dashboard and streamed frames, and exited
  cleanly on Ctrl-C. `./twinlane qnx` is to be confirmed on the laptop
  with the SDP.
- Links checked (`tools/check_links.py`: 0 broken).

## 0.6.22 - 2026-12-14 [#0622---2026-12-14]

Protocol 5, unchanged; no code in the service changed. Theme: a name and a
look. The product is **Twinlane**; the code, the commands and the repository
stay score-aip. Branch `harsh/v0.6.22`.

### Better than 0.6.21 [#better-than-0621]

| | 0.6.21 | 0.6.22 |
|---|---|---|
| What judges see first | "score-aip", a code name | Twinlane, with a mark: a two-lane road, the solid amber centre line the co-pilot never crosses |
| Logo, link card, Devpost thumbnail | none | `docs/brand/`, written by `tools/make_brand.py`, the name drawn as outlines |
| The dashboard | the code name in the header | the mark and the name, a favicon, the code name in the subtitle |
| The video | frames in Fira Sans, "score-aip" on the end card | frames in Barlow, the brand's type; the logo on the end card; the narration says Twinlane |

### Added [#added-3]

- `docs/BRAND.md`: when to write Twinlane and when score-aip, the files,
  the colours (the dashboard's), the type (Barlow).
- `tools/make_brand.py` and `docs/brand/`: the mark (SVG and PNG at 512,
  180, 32 px), the logo for dark and light backgrounds, a 1200 x 630 link
  card, a 1200 x 800 Devpost thumbnail.

### Changed [#changed-3]

- README: the logo (light and dark) and the product name at the top.
- Devpost text: the project name and the thumbnail to upload.
- The storyboard and its frames.

### Verified [#verified-2]

- `make test` passes, including the storyboard check after regenerating it.
- The dashboard was replayed in a headless browser with no page errors.
- Every brand file was looked at, the mark down to 16 px. Links checked;
  the release rehearsal passes.

## 0.6.21 - 2026-12-14 [#0621---2026-12-14]

Protocol 5, unchanged. Theme: Dhairya's bug list. One real QNX build error,
fixed at its cause; the rest were demos run by hand against a service
started without its trust key or packages, which now say so and how to fix
it. Branch `harsh/v0.6.21`.

### Better than 0.6.20 [#better-than-0620]

| | 0.6.20 | 0.6.21 |
|---|---|---|
| A QNX SDP 8.0 build | failed: `'_NTO_TRACE_USERFIRST' undeclared` in `os/qnx/aip_server_qnx.c` | the file includes `<sys/trace.h>`; the stub headers now have the constant where the SDP does, so `make qnx-check` reproduces the error without the include |
| A service started with no options | refused every package with SIGNATURE_INVALID, which looked like a wrong key | says at start-up that it trusts no key and how to fix it; a refused verify says "no trusted key in DIR" or "does not check out against the N keys in DIR" |
| demo_lifecycle run by hand against it | 15 of 23 checks failed with no reason given, and one line printed uninitialised memory | the first refusal comes with a hint; no stray bytes |
| demo_stress / demo_secpol run alone | "0/2000 answered", "package lifecycle refused" | they say perception is not installed and how to install it, and exit 2 |
| Running one demo correctly | only the test suite set the service up | `scripts/run_demo.sh <demo>` (`sudo` for `demo_secpol`) |

### Fixed [#fixed-2]

- The QNX build error above. Every other constant in the stub headers was
  checked against where QNX documents it.
- `scoreai_load()` clears the caller's session handle and model info first,
  so a refused load leaves nothing to misread.
- demo_lifecycle's "(expected ...)" lines missed their closing bracket.
- `test_core` set its partial-plan deadlines from the first, possibly cold,
  full plan; two checks failed once right after a machine started. The base
  is now the fastest of three plans.

### Added [#added-4]

- `scripts/run_demo.sh` and `tests/test_run_demo.sh`; an end-to-end block
  for a service that trusts no key.
- Start-up log line `trust: N public key(s) in DIR`, or that it has none.

### Not a bug [#not-a-bug]

- The packages are signed by the key in `models/trust/dev.pub`: all eight
  verify against it (`python3 tools/aipkg.py verify <pkg> --pub
  models/trust/dev.pub`).

### Verified [#verified-3]

- `make test` passes, and so does `make qnx-check`. The QNX check fails with
  the original error when the include is removed.
- The three reported demos pass through `scripts/run_demo.sh`.
- The new end-to-end block failed before the fixes and passes after them.
- Links checked; the release rehearsal passes.

## 0.6.20 - 2026-12-14 [#0620---2026-12-14]

Protocol 5, unchanged; no code in the service changed. Theme: the last
steps before submitting. Every release is on main now, and the QNX run
leaves the video ready to record. Branch `harsh/v0.6.20`.

### Better than 0.6.19 [#better-than-0619]

| | 0.6.19 | 0.6.20 |
|---|---|---|
| What main holds | release 0.5.0; 0.6.0 to 0.6.19 waited in open pull requests | every release: PRs #62 to #81 merged in order on 14 Dec, each with its own merge commit, CI green |
| Video numbers after the QNX run | a command to run by hand | the run writes `results/qnx-<date>/VIDEO_SCRIPT.md`, the storyboard filled with its numbers and naming any scene it does not support |
| Redoing the steps on this computer after the run | run the run again | `scripts/qnx_run.sh results <folder>`: the drive check, the Linux comparison, the kernel trace report and the storyboard, with no QNX |
| `scripts/qnx_run.sh` usage text | two lines short of its header | the whole header, however long it grows |
| Our codelab in QNX's official repo (qnx/codelabs#146) | as of 0.6.5, 17 pages | regenerated from 0.6.19, 20 pages with freeing space and shadow mode; claat renders it and that repository's 41 tests pass |

### Added [#added-5]

- `scripts/qnx_run.sh results DIR`; `tests/test_qnx_results.sh` runs it on a
  copy of the Linux reference and checks a folder that does not exist is
  refused.

### Changed [#changed-4]

- The runbook, checklist and storyboard copy the run's `VIDEO_SCRIPT.md`
  over `docs/VIDEO_SCRIPT.md` and commit it with the results.
- `docs/SUBMISSION.md` and `docs/CONTEXT.md` describe the merged state; the
  checklist starts at tagging and runs the QNX run on main.

### Fixed [#fixed-3]

- The end-to-end crash-storm check failed once in CI under ThreadSanitizer
  although the supervisor had paused: it timed the restart with
  `scoreai wait`, which starts only after `scoreai crash` has exited, while
  the 500 ms pause starts when the service dies (about 190 ms earlier on
  that runner). It now times from the crash command and requires the
  supervisor's log to show both pauses; with the pause removed it fails.

### Verified [#verified-4]

- `make test` (with the new test), the release rehearsal, links checked;
  the new test failed before the change and passes after.

## 0.6.19 - 2026-12-14 [#0619---2026-12-14]

Protocol 5, unchanged. Theme: what a judge sees. The shadow from 0.6.18
shows on the dashboard as it counts, the co-pilot is described as what it
is from the first paragraph, and the storyboard can no longer point at the
wrong scene. No code in the service changed. Branch `harsh/v0.6.19`.

### Better than 0.6.18 [#better-than-0618]

| | 0.6.18 | 0.6.19 |
|---|---|---|
| The shadow on the dashboard | two lines on the timeline, at 0 s and 37 s | a Shadow row in the Models panel, counting as it goes: 1,005 scans and 82.1% agreement at 20 s; after the crash test it says the shadow ended with the service and keeps its last numbers |
| When the dashboard says the shadow ended | up to a second after the crash | the frame in which the drive sees the restart |
| How big the co-pilot is | "LLM co-pilot" in the opening; 449,760 parameters only further down | said in the opening: a small language model, small on purpose so the demo runs in a QNX virtual machine, handled as a large one would be |
| Scenes with a diagram frame | written by hand, and wrong since 0.6.18 (said 14 for the end card, now scene 15) | counted from `video/frames/`; a test holds the storyboard to it |

### Added [#added-6]

- Drive frames carry `shadow` (frames compared, agreed, dropped, p99, the
  commonest disagreement, `live`), documented in `docs/FORMATS.md`;
  `tests/check_drive.py` checks the frames carried it.

### Changed [#changed-5]

- README and Devpost text: the co-pilot's size in the opening paragraphs.
- Storyboard: the shadow scene's picture is the live Shadow row.

### Fixed [#fixed-4]

- The storyboard and `docs/SUBMISSION.md` named scene 14 for the end card's
  diagram frame; it is scene 15.
- `test_core`'s planner shadow check failed under ThreadSanitizer when a
  plan took over a second (1.19 s): its requests had no deadline, so each
  shadow frame got the 1 s default and one timed out. They carry a 60 s
  deadline now; the shadow's budget follows a request's own deadline.

### Verified [#verified-5]

- `make tsan`: all tests pass, no warnings. One earlier run also failed
  `demo_stress` under the sanitizer (the service briefly unavailable,
  1,567 of 2,000 answers within 50 ms); it passed on the rerun and on every
  run before, so we record it rather than claim a cause.
- `make test`, the storyboard check and its tests; a 38 s
  drive with a shadow replayed in the dashboard and looked at in a browser
  at 20 s and after the crash test; links checked; the release rehearsal.

## 0.6.18 - 2026-12-14 [#0618---2026-12-14]

Protocol 5, unchanged: one new package op (7) and one new error code (16);
no message layout changed. Theme: a new model has to prove itself on the
car's own inputs before it drives. Branch `harsh/v0.6.18`.

### Better than 0.6.17 [#better-than-0617]

| | 0.6.17 | 0.6.18 |
|---|---|---|
| Knowing a new model version answers right on this car | nothing between "verified" and "active": the signature says who built it, timing admission says it is fast enough | shadow mode: it answers copies of every request the active version answered, never a client, and the service compares the two class by class |
| Holding back a version that has not been compared | not possible | `shadow_frames=N` in `deploy.conf`: activation is refused (`SHADOW_PENDING`) until N frames are compared; rollbacks and the first activation are never held |
| Cost to the safety lane | n/a | none measured: the shadow runs only on QM workers, in slices of at most 2 ms, from a bounded ring; perception p99 416 us and 0 missed deadlines in the drive with a shadow |
| What the drive shows | perception 1.0.0 only | perception 1.1.0 compared on 1,850 scans beside 1.0.0: 87.6% agreement, 0 copies dropped, most often CAUTION where 1.0.0 said CLEAR (101 scans) |
| Unit checks | 527 | 582 (test_core 201 to 256) |
| Codelab | 16 steps, about 57 minutes, 16 outputs checked | 17 steps, about 62 minutes, 18 outputs checked |

### Added [#added-7]

- Package op `AIP_PKG_SHADOW` (7): `<version>` starts a shadow, `-` stops
  it, `?` reports, `?rN` reads row N of the comparison matrix. At most 4
  shadows, a 32-frame ring each; outputs of up to 8 float32 values are
  compared by the class they pick, others byte for byte; state is kept in
  memory only.
- `scoreai_pkg_shadow()`, `scoreai_pkg_shadow_report()`, error code
  `SCOREAI_PKG_SHADOW_PENDING` (16); `scoreai pkg shadow`; a service older
  than 0.6.18 answers `ENOSYS`.
- `shadow_frames=N` in a `deploy.conf` rule.
- `/dev/score/status` lists running shadows.
- `demo_drive -S <version>`; the scripts that run the drive pass `-S 1.1.0`
  and `tests/check_drive.py` checks the shadow's verdict reached the
  timeline.
- Codelab step 17; end-to-end block for the activation rule; a shadow
  scene in the video storyboard.
- Upstream finding F12 (`docs/UPSTREAM.md`), PRD R47, a safety-case claim
  and a security control.

### Changed [#changed-6]

- `aip_pkg_read_verified()` returns `NOT_FOUND` for a version that does not
  exist, as activation already did, instead of `NOT_VERIFIED`.

### Verified [#verified-6]

- `make test` (582 unit checks, both end-to-end suites), `make tsan` with
  no warnings, `make qnx-check`, the codelab run as a reader runs it
  (18 of 18 outputs), the Linux reference drive with the shadow, links
  checked, the release rehearsal.
- Deliberately broken builds fail the tests: with the copy into the ring
  removed, 8 checks fail; with the activation rule removed, the gate checks
  fail.

## 0.6.17 - 2026-12-14 [#0617---2026-12-14]

Protocol 5, unchanged. Theme: the people who judge it. A page that takes the
four criteria one by one, a sourced case for why the problem matters, and a
video storyboard whose numbers come from the run itself. No code in the
service changed. Branch `harsh/v0.6.17`.

### Better than 0.6.16 [#better-than-0616]

| | 0.6.16 | 0.6.17 |
|---|---|---|
| A judge checking a criterion | the README and twenty docs to search | `docs/JUDGES.md`: each criterion, the claims, the code and the output that shows them |
| Why the problem matters | said, without sources | sourced: 150+ ECUs in some premium cars moving onto a few computers (McKinsey), QNX in more than 275 million vehicles, UN Regulation No. 156, ISO/PAS 8800 |
| The video script | 13 shots of QNX console, numbers typed in by hand, no plain-words opening | 14 scenes from the plain problem to the QNX details, every number filled from a results folder, a scene the run does not support marked for a rewrite; 2:55 |
| Pictures for the scenes without footage | none | four diagram frames in the dashboard's colours (`video/frames/`) |

### Added [#added-8]

- `docs/JUDGES.md`, linked from the top of the README.
- README: "Why it matters", with sources.
- `video/script.json` (the storyboard's words), `tools/video_numbers.py`
  (fills the numbers from a results folder and writes
  `docs/VIDEO_SCRIPT.md`, with a YouTube description, chapters and
  sources), `tests/test_video_numbers.py`; `make test` checks the
  storyboard is up to date.
- `video/frames/`: the problem, the updates, what score-aip is, the end
  card; `make_frames.py` draws them.

### Fixed [#fixed-5]

- The README said the codelab takes about 50 minutes; it takes about 57.
- The README counted only the first real ONNX Runtime run.

### Verified [#verified-7]

- `make test`, the storyboard check and the generator's tests; the release
  rehearsal; links checked.

## 0.6.16 - 2026-12-14 [#0616---2026-12-14]

Protocol 5, unchanged. Theme: one number in 0.6.15 was an estimate. It is
measured now, and the estimate was wrong. Branch `harsh/v0.6.16`.

### Better than 0.6.15 [#better-than-0615]

| | 0.6.15 | 0.6.16 |
|---|---|---|
| How long the run stopped at its deadline would have taken | "hours", estimated | 48 minutes, measured: a run that finishes did 100,000 passes in 115 ms inside ONNX Runtime 1.29.1, 1.15 µs a pass |
| Checks against the real library | 10, one run | 11, a second run: 11 of 11 |
| Round trip, ONNX Runtime against the built-in runtime | one run, which made ONNX Runtime look faster | two runs: about the same (p50 49.1 against 51.1 µs, then 73.1 against 65.1 µs) |

### Added [#added-9]

- `tests/ort_real.sh` times a Loop run that finishes and reports the cost
  of a pass and of the whole stopped run (`pass_us`, `full_run_h` on the
  RESULT line).
- `results/onnxruntime-20261214/`: the second run (2284fde, 11 of 11).

### Fixed [#fixed-6]

- The README, architecture, results, the Devpost text, the 0.6.15 notes
  and `tests/make_loop_onnx.py` said the stopped run would have taken
  hours; it would have taken 48 minutes.

### Verified [#verified-8]

- onnx-check run 49151950974 at 2284fde: 11 of 11 against ONNX Runtime
  1.29.1, under `-X` too.
- `make test` and the release rehearsal.

## 0.6.15 - 2026-12-14 [#0615---2026-12-14]

Protocol 5, unchanged. Theme: the ONNX Runtime adapter had only ever met a
stand-in library. Now the real ONNX Runtime 1.29.1 has run it, in CI and
only on request: one file downloaded and checked against its SHA-256, ten
checks, all passed. Preparing that run found a lock held across an
inference. Branch `harsh/v0.6.15`.

### Better than 0.6.14 [#better-than-0614]

| | 0.6.14 | 0.6.15 |
|---|---|---|
| Evidence that the adapter works with the real ONNX Runtime | none: every test loaded the stand-in `tests/fake_ort.c` | ONNX Runtime 1.29.1 on GitHub's Linux runner, 10 of 10 (`tests/ort_real.sh`, `results/onnxruntime-20261214/`) |
| The same network through both runtimes | not compared | 64 of 64 the same class, scores within 7.6e-06 of each other and of the trainer's (`demo_onnx`) |
| A run past its client's deadline, with the real library | shown with the stand-in only | a Loop asked for 2.5 billion passes stopped inside ONNX Runtime 104 ms after a 100 ms deadline; ONNX Runtime's own log line says why (these notes first said the run would take hours; measured in 0.6.16, it would take 48 minutes) |
| Threads of ONNX Runtime's own | claimed (one intra-op and one inter-op thread, sequential) | counted: 2 threads without the library, 2 with it, 2 after every run |
| `-X` with the real library | not tried | sessions created and runs served under the lock, and the deadline stop |
| The warm-up inference of an ONNX model | in `session_create()`, under the core lock, once per session | once in `model_load()`, outside the lock; creating a session runs nothing |

### Added [#added-10]

- `.github/workflows/onnx-check.yml`: downloads one file, the ONNX Runtime
  1.29.1 release for Linux x64, checks its SHA-256, builds and runs
  `tests/ort_real.sh`. It runs only when asked: the Run workflow button
  (once the file is on main) or a push to the branch `onnx-check`.
- `tests/ort_real.sh`: the adapter against a real `libonnxruntime.so.1`,
  ten checks and one RESULT line; usable by hand with any ONNX Runtime
  from 1.14 on.
- `demo/demo_onnx.c`: perception 1.1.0 (built-in runtime, safety domain)
  and perception-onnx 1.1.0 (ONNX Runtime, QM domain) on the trainer's 64
  held-out test vectors: class agreement, score differences, accuracy and
  round trip. Without ONNX Runtime it says how to give the service one and
  exits 2.
- `tests/data/loop.onnx`, written by `tests/make_loop_onnx.py`: a Loop
  model whose running time the caller picks with the speed value, with an
  open batch dimension.
- `tests/e2e_onnx.sh`: demo_onnx reports a runtime that answers
  differently, and a missing one (19 cases).

### Changed [#changed-7]

- `ci.yml` skips the `onnx-check` branch; its test step names 527 unit
  checks.

### Fixed [#fixed-7]

- The ONNX adapter ran its warm-up inference in `session_create()`, which
  the core calls under its lock (`session_new_locked()`): for a heavy model,
  every session opened would have held up every request, safety ones too,
  for a whole run. It now runs once in `model_load()`, outside the lock,
  and a model that cannot run on zeros is refused at load. The two new
  checks in `test_backends` were red before the change.

### Verified [#verified-9]

- `make test`: 527 unit checks (test_backends 134) and every end-to-end
  suite; `make qnx-check`.
- onnx-check run 49150556534 at 0b18291: 10 of 10 against ONNX Runtime
  1.29.1, under `-X` too.

### Not done [#not-done]

- ONNX Runtime on QNX: the image has none until QNX's port is built for it.
- The QNX run (`doctor`, then `all`) on this branch, and the tags: they
  need the SDP and a laptop.

## 0.6.14 - 2026-12-14 [#0614---2026-12-14]

Protocol 5, unchanged. Theme: the QNX run is the one step only a person
with the SDP can take, and the newest code (the ONNX Runtime adapter and
`-X`) had been checked against stub headers only. A difference in the real
headers would have stopped the whole run at its build. Now it cannot.
Branch `harsh/v0.6.14`.

### Better than 0.6.13 [#better-than-0613]

| | 0.6.13 | 0.6.14 |
|---|---|---|
| A real-SDP header that differs from our stubs in `backends/backend_onnx.c` or `os/qnx/aip_nocode_qnx.c` | found when `make` fails in the middle of the QNX run | found by `scripts/qnx_run.sh doctor`, which compiles both files with `qcc` against the SDP first and names the error and the command that builds without that part |
| Building without `-X` | not possible | `make NOCODE=0` (also `NOCODE=0 scripts/qnx_run.sh all`): `-X` then refuses to start, so only the run's third instance fails and every other result stands |
| The runbook's build table | no entry for either file | both, with their switches |

### Added [#added-11]

- `NOCODE` in the Makefile; the no-new-code lock compiles to a refusal
  with `NOCODE=0` on QNX and Linux, and `test_nocode` skips in such a
  build.
- Two probes in `scripts/qnx_run.sh doctor`, checked with a stand-in
  `qcc` for both outcomes.

## 0.6.13 - 2026-12-14 [#0613---2026-12-14]

Protocol 5, unchanged. Theme: real ONNX models load, and the documents a
judge reads first say what has shipped. Branch `harsh/v0.6.13`.

### Better than 0.6.12 [#better-than-0612]

| | 0.6.12 | 0.6.13 |
|---|---|---|
| An ONNX model exported from PyTorch with a dynamic batch axis | refused at load ("not fixed"), like most models from the wild | loads; the dynamic first dimension is served as a batch of one, with a log line saying so. Other dynamic dimensions, and 1-D tensors of dynamic length, are still refused |
| docs/DEVPOST.md, "What's next" | listed version removal and the no-new-code lockdown, both already shipped | names what is left; the package-draft bullet names remove (finding F6) |
| docs/SAFETY_CASE.md | no argument for QM-only runtimes or for removal | both, each with its tests |
| Unit checks | 520 | 525 |

### Changed [#changed-8]

- `backends/backend_onnx.c`: a dynamic first dimension of a tensor with
  more than one axis is bound as 1; the refusal message says a dynamic
  batch is fine.
- `tests/test_backends.c`: a [-1,65] to [-1,4] model loads and answers one
  sample; dynamic non-batch input and output dimensions are refused.
- docs: ARCHITECTURE, DEVPOST, SAFETY_CASE, RESULTS.

## 0.6.12 - 2026-12-13 [#0612---2026-12-13]

Protocol 5, unchanged. Theme: audited and measured. The code of the last
three releases went through the analysers, which this time also covered
the runtimes that parse model bytes; the cost of `-X` was measured rather
than assumed; and two rough edges a judge or an operator would meet are
gone. Branch `harsh/v0.6.12`.

### Better than 0.6.11 [#better-than-0611]

| | 0.6.11 | 0.6.12 |
|---|---|---|
| Static analysis of `backends/` (AIPW and AIPL parsers, the ONNX Runtime adapter) | never run: earlier audits covered core, client, os/linux, tools and demo only | gcc `-fanalyzer`, clang `--analyze`, cppcheck: nothing found; the 0.6.9 to 0.6.11 code: nothing new (A6 only, as before) |
| What `-X` costs a request | not measured | measured on Linux, where the filter runs on every system call: p50 92 to 115 µs and p99 158 to 242 µs with and without it, below the run-to-run spread |
| `make test` on a kernel without seccomp | `test_nocode` and the `-X` end-to-end checks would fail | they say "skipped (this kernel has no seccomp)"; a filter the kernel refuses still fails |
| `scoreai pkg remove` | "remove: OK" | "remove: OK, freed 68.6 KiB" |
| Unit checks | 519 | 520 |

### Added [#added-12]

- `results/linux-20261213/nocode-0.6.11.txt` (the `-X` measurement) and
  `results/linux-20261213/codelab-0.6.12.txt`.
- docs/AUDIT.md: the re-audit, how each new test was seen failing, and
  `backends/` in "How to repeat it".

### Changed [#changed-9]

- `aip_pkg_remove()` reports the bytes it freed; the reply's detail and
  the log carry them.
- `tests/test_nocode.c` and `tests/e2e_onnx.sh` skip without seccomp.
- docs: RESULTS, ARCHITECTURE, CODELAB step 16.

## 0.6.11 - 2026-12-13 [#0611---2026-12-13]

Protocol 5, unchanged. Theme: an attacker brings no code. Since 0.6.9 the
runtimes open their libraries before the QNX lockdown, so once the service
serves it needs no new executable code. `-X` makes that a rule the kernel
enforces: a hijacked service can no longer load a library, make memory
executable or run another program. Branch `harsh/v0.6.11`.

### Better than 0.6.10 [#better-than-0610]

| | 0.6.10 | 0.6.11 |
|---|---|---|
| New code in a hijacked service on QNX | a library could still be loaded and memory made executable (`prot_exec`, `prot_write_and_exec` kept) | with `-X`, both denied and locked after start-up: 32 abilities locked, a `code:` line in the status file |
| The same on Linux | allowed | with `-X`, a seccomp filter on every thread (TSYNC) refuses executable mappings, `execve` and other ABIs |
| Tests of that rule | none | `tests/test_nocode.c`: 10 checks, each way to new code refused, also from a thread started before the lock; dropping TSYNC, the `execve` rule or the `PROT_EXEC` test fails it. `e2e_onnx.sh`: the service under `-X` shows Seccomp 2 and still serves and installs |
| If the kernel refuses `-X` | (no `-X`) | the service says why and exits instead of serving without it |
| On real QNX | (no `-X`) | an isolated third instance in the QNX run (`nocode.txt`), so a surprise there cannot spoil the other results |
| Unit checks | 509 | 519 |

### Added [#added-13]

- `score-aip -X` on QNX and Linux: `core/aip_nocode.h`,
  `os/qnx/aip_nocode_qnx.c`, `os/linux/aip_nocode_linux.c`.
- `tests/test_nocode.c`; a `-X` section in `tests/e2e_onnx.sh`.
- `nocode.txt` and `service3.log` in the QNX run
  (`scripts/guest/run_all.sh`, docs/RUNBOOK_QNX.md).
- `prot_exec` and `prot_write_and_exec` in the stub sysroot.

### Changed [#changed-10]

- docs: README, ARCHITECTURE, SECURITY, SAFETY_CASE, PRD R46, ROADMAP,
  RESULTS, DEVPOST, CONTEXT.

### Not yet [#not-yet]

- `-X` is off by default until the QNX run shows it serving.

## 0.6.10 - 2026-12-13 [#0610---2026-12-13]

Protocol 5, unchanged (one more value for the package operation). Theme:
free space on a small target without losing the way back. A car's computer
kept every version ever installed until its store was full; the S-CORE
package draft has no way out, which is our upstream finding F6. Now a
version nothing needs can be removed, and the ones the car may need next
cannot. Branch `harsh/v0.6.10`.

### Better than 0.6.9 [#better-than-069]

| | 0.6.9 | 0.6.10 |
|---|---|---|
| Removing a version from the store | not possible: the store only grew | `scoreai pkg remove <name> <version>` |
| Removing the active version, or the one a rollback would select | (no removal) | refused (`VERSION_IN_USE`), and the reply says which rule applied |
| A different package published under a removed version | (no removal) | still an identity conflict: the store keeps the removed version's hash, so the version keeps meaning one model |
| A removal cut short by a power loss | (no removal) | never half a package: the version leaves the store by one `rename()`, and the store finishes the deletion when it opens |
| A new client asking an older service to remove | (no removal) | "the service is 0.6.9; removing versions needs 0.6.10 or later", instead of "bad argument" (checked against a real 0.6.9 service) |
| The codelab | 15 steps, 15 of 15 outputs as shown | step 16 "Free space on a small target": 16 of 16 |
| The ONNX library message with no `SCOREAI_ORT_LIB` | named only the last default it tried | names both defaults |
| Unit checks | 484 | 509 (25 for removal) |

### Added [#added-14]

- `aip_pkg_remove()`, `AIP_PKG_REMOVE` (6), `SCOREAI_PKG_VERSION_IN_USE`,
  `scoreai_pkg_remove()`, `scoreai pkg remove`. The core puts the reason
  for a refusal in the reply's detail and logs each removal.
- `<name>/.removed.<version>` (the removed version's aggregate hash) and
  `<name>/.removing.*` in the store (docs/FORMATS.md).
- Codelab step 16; `results/linux-20261213/codelab-0.6.10.txt`.
- 25 checks in `tests/test_pkg.c`; a removal block in `tests/e2e_linux.sh`.

### Changed [#changed-11]

- Rollback's choice is one function, shared by rollback and remove; the
  candidate is copied with `AIP_VER_MAX` (as a parameter, `sizeof` would
  have been a pointer's size and cut versions longer than seven
  characters, such as 10.10.10).
- Register checks a removed version's hash before the stored copy.
- The ONNX Runtime adapter's missing-library message.
- docs: UPSTREAM F6 (what we built, and the two rules a draft `remove()`
  should carry), SPEC_MAPPING, ARCHITECTURE, FORMATS, PRD R45, ROADMAP,
  README, RESULTS, CONTEXT.

## 0.6.9 - 2026-12-13 [#069---2026-12-13]

Protocol 5, unchanged. Theme: ONNX models, kept in their lane. S-CORE
names ONNX Runtime for QM work and QNX lists it among its ported
inference runtimes; the Makefile had offered it since v0.1 for a source
file that never existed. Now ONNX models run through ONNX Runtime in the
QM domain, and the service refuses them in the safety domain. Branch
`harsh/v0.6.9`.

### Better than 0.6.8 [#better-than-068]

| | 0.6.8 | 0.6.9 |
|---|---|---|
| ONNX models | `make BACKENDS="... onnx"` pointed at a file that never reached `backends/`; PRD R2 said it shipped in v0.2 | `backends/backend_onnx.c` in every build: any ONNX Runtime from 1.14 on, opened at start-up; `perception-onnx` 1.1.0 is the brake network exported to ONNX |
| A runtime whose library is missing | (no such runtime) | listed "unavailable", its packages refused at verification with the reason in the log, every other model served |
| A QM runtime in the safety domain | (no such rule) | refused at activation, with the reason in the reply, and at load for a version activated before the config changed |
| A run past its client's deadline, inside ONNX Runtime | (no ONNX Runtime) | stopped through `RunOptionsSetTerminate()`: a 100 ms deadline answered after 103 ms |
| Threads ONNX Runtime starts | (no ONNX Runtime) | none: one intra-op and one inter-op thread, so inference runs on the QM worker under its budget |
| A package source of the CI runner image down | the pull-request run of 0.6.8 failed before building: packages.microsoft.com answered 403 and `apt-get update` exited 100 | `scripts/ci_tools.sh` installs from the Ubuntu lists that did download; only a package that cannot be installed fails |
| The drive trace step after a failed build | ran anyway and added a misleading "No such file" error | runs, and uploads, only after a successful build |
| The roadmap | listed COID-death pulses (shipped in 0.5.0) and asynchronous QM requests (0.3.0) as future work | done items listed as done, next steps current; UPSTREAM counts eleven findings |
| Unit checks | 452 | 484 (32 for the ONNX Runtime adapter), and 13 end-to-end ONNX cases |

### Added [#added-15]

- `backends/backend_onnx.c`, runtime id `onnxruntime`: one float32 input
  and output with fixed shapes; `dlopen()` of `SCOREAI_ORT_LIB` (a named
  library that fails is not replaced) or `libonnxruntime.so.1`/`.so`;
  verified bytes in, never a path; one thread, no spinning;
  `interrupt()` = `RunOptionsSetTerminate()`; input copied, output bound,
  a warm-up run; ONNX Runtime's log lines in the service log.
- `third_party/onnxruntime/`: the C API header of ONNX Runtime 1.14
  (MIT), so the compiler allows only C API 14 calls.
- `aip_backend_t.qm_only` and `aip_pkg_runtime()`; `version()` "0.0.0"
  means unavailable.
- `models/packages/perception-onnx-1.1.0` and its `qm` rule in
  `models/deploy.conf`.
- `tests/fake_ort.c`, a stand-in library with the same C API signatures;
  `tests/e2e_onnx.sh`; 32 checks in `tests/test_backends.c`.
- `scripts/ci_tools.sh` and `tests/test_ci_tools.sh` (in `make test`).
- `score-aip -h` names `SCOREAI_ORT_LIB`.

### Changed [#changed-12]

- `onnx` is in the default `BACKENDS`; `make qnx-check` compiles the
  adapter (`dlfcn.h` and `pthread_once` in the stub sysroot).
- The QNX service lists its runtimes, which opens their libraries, before
  `lockdown()`.
- CI and the release workflow install their tools with
  `scripts/ci_tools.sh` (the release workflow inline for older tags); the
  drive trace step needs a successful build.
- SECURITY.md lists the domain monitor, the supervisor, the fuzzing and
  the ONNX Runtime rules as controls, and the gap that ONNX Runtime is not
  isolated from the service.
- docs: README, ARCHITECTURE (the adapter's rules and reasons), PRD R2,
  SPEC_MAPPING, ROADMAP, UPSTREAM, RESULTS, DEVPOST, CONTEXT.

### Not yet [#not-yet-1]

- A run with the real ONNX Runtime: the adapter is tested against the
  stand-in library. The cross-check against the built-in network waits
  for that run.

## 0.6.8 - 2026-12-13 [#068---2026-12-13]

Protocol 5, unchanged. Theme: make the last steps safe to take in a hurry.
The steps that come after the QNX run and at release time, when there is
least time, now refuse a mistake instead of quietly making it, and the
release is rehearsed on every push. Branch `harsh/v0.6.8`.

### Better than 0.6.7 [#better-than-067]

| | 0.6.7 | 0.6.8 |
|---|---|---|
| `compare_results.py --write docs/RESULTS.md` with a mistyped QNX results directory | read it as an empty run and replaced the measured table with "not recorded" in every row, silently | refuses it, and a directory without `results.txt`; the document is left alone |
| The release workflow's tarballs and notes | tried only when a tag is pushed | rehearsed in CI on every push (`tools/release_dry_run.sh`) |
| A release rehearsal with the full suite | in this checkout, which has git-ignored files a fresh one lacks | `tools/release_dry_run.sh -t` in a clean worktree before the push (0.6.7's link check passed here and failed on CI's fresh checkout for that reason; fixed in 0.6.7) |
| What the QNX run's `fuzz.txt` should say | not described | the hostile-input counts, "0 other" |
| docs/CONTEXT.md, read first by contributors and coding agents | still described v0.2 | the release state, the tools since, and their rules |

### Added [#added-16]

- `tests/test_compare_results.py`, in `make test`.
- A CI step: `tools/release_dry_run.sh "v$(make -s version)" HEAD`.

### Changed [#changed-13]

- `tools/compare_results.py` refuses a missing directory, and one without
  `results.txt` when writing.
- docs/RUNBOOK_QNX.md (`fuzz.txt`), docs/CONTEXT.md.

## 0.6.7 - 2026-12-13 [#067---2026-12-13]

Protocol 5, unchanged. Theme: aim the tests where the attacks and the
rot would be. Hostile bytes now reach a real model through its domain
monitor, the monitor's parser is fuzzed, and every link and path the docs
name is checked on each build. Branch `harsh/v0.6.7`.

### Better than 0.6.6 [#better-than-066]

| | 0.6.6 | 0.6.7 |
|---|---|---|
| Hostile inputs reaching a real model | none: the fuzzer's invokes went to random session handles | 100,000 random inputs to perception through its domain monitor (NaN, infinities, denormals, wrong sizes) under ASan + UBSan: every reply a defined outcome, no sanitizer report, no leak; 1,500 in every CI job |
| Malformed monitor files | four hand-made ones in the unit tests | 3,000 mutations of the shipped monitor: 1,417 refused, 1,583 accepted and checked with NaN and infinite inputs; clean under ASan + UBSan |
| Links and paths in the docs | unchecked; the PRD named a demo that no longer exists | 62 relative links, their anchors and 248 named paths checked by `make test`; the PRD fixed |

### Added [#added-17]

- `tools/check_links.py`, run by `make test`: every relative link and
  anchor in README.md and the docs, and every repository path named in
  inline code, must exist.
- `demo_fuzz`: a phase of hostile inputs to perception through a real
  session.
- `test_core`: the monitor parser against 3,000 mutated files.

### Fixed [#fixed-8]

- docs/PRD.md named a benchmark from before the rewrite (bench_mixed) for
  its success metrics; it is `demo/demo_mixed.c` (and the drive,
  `demo/demo_drive.c`).

### Changed [#changed-14]

- 452 unit checks (`test_core` 201). docs/AUDIT.md records the fuzzing.

## 0.6.6 - 2026-12-13 [#066---2026-12-13]

Protocol 5, unchanged. Theme: rehearse what has never run. The release
workflow is rehearsed for every tag before anyone pushes one, the
supervisor's new SIGCHLD wait is checked against QNX's own pages, and a
crash storm can no longer turn the supervisor into a CPU hog. Branch
`harsh/v0.6.6`.

### Better than 0.6.5 [#better-than-065]

| | 0.6.5 | 0.6.6 |
|---|---|---|
| A client that crashes the service in a tight loop for 5 s | 490 restarts, 0.74 s of CPU for the supervisor and its services | 14 restarts (from the fifth within 10 s, each waits 500 ms), 0.02 s of CPU; rare crashes still back in about 5 ms; never given up on |
| The release workflow | its first run would have been the tag push at the deadline | rehearsed for all seven tags in docs/SUBMISSION.md: every one ready (`tools/release_dry_run.sh`) |
| The tag commands in a clone made with `--single-branch` | `origin/harsh/v0.6.1` does not resolve | the release branches are fetched explicitly |
| A bounds-only domain event in the black box | "novelty 0.00x" (true, but noise) | "outside the trained domain (bounds)"; the novelty only when it is the reason |
| The codelab and the black box | domain events not shown | step 15 shows the black box keeping each domain change |
| What `scoreai status` says about the supervisor | "restarts the service if it dies or hangs" | what it does since 0.6.3; QNX's status file also gives the start-up limit |
| The supervisor's `sigtimedwait()` and `sigprocmask()` on QNX | unchecked | checked against the QNX 8.0 reference pages (docs/AUDIT.md) |

### Added [#added-18]

- `tools/release_dry_run.sh [-t] <tag> <commit>`: the release workflow's
  steps that need no GitHub, in a throwaway worktree: build, optionally
  `make test`, the version check, the tarballs and the release notes.
- The restart-storm limit in the `-W` supervisor: from the fifth restart
  of a service that was up within 10 s, each start waits 500 ms, logged
  ("5 restarts in 1.2 s; next start in 500 ms").
- Codelab step 15 shows `scoreai blackbox | grep " domain "`.

### Changed [#changed-15]

- A domain event's description names the reason: `(bounds)`,
  `(novel, 1.50x the threshold)` or `(bounds; novel, ...)`.
- `scoreai status`'s supervisor line; the heartbeat line of QNX's
  `/dev/score/status` gives the start-up limit.
- `tools/measure_restart.sh` defaults to four crashes and counts storm
  pauses.
- docs/SUBMISSION.md: fetch the release branches explicitly, rehearse the
  tags; docs/RELEASING.md step 6 starts with the rehearsal.

## 0.6.5 - 2026-12-13 [#065---2026-12-13]

Protocol 5, unchanged. Theme: leave nothing behind. The scripts a judge or
a reader runs (the Linux demo, the codelab, the end-to-end test) now wait
for the service instead of guessing, clean up after themselves, and touch
nothing that is not theirs; the codelab in QNX's official codelabs is
generated from the checked one. Branch `harsh/v0.6.5`.

### Better than 0.6.4 [#better-than-064]

| | 0.6.4 | 0.6.5 |
|---|---|---|
| `scripts/linux_demo.sh` starting the service | slept 0.5 s and hoped it was up | waits until it answers (`scoreai wait`); shows its log if it never does |
| After the demo | left its work directory, with the store, in `/tmp` on Ctrl-C, and its black box in `/dev/shm` on every run | leaves nothing (checked after the web mode and the full 42 s run) |
| The end-to-end test | left one black box in `/dev/shm` per run | leaves none |
| The codelab when another program's crash report is in `/tmp` (the drive demo's crash test writes one) | step 13 failed ("tail: option used in invalid context"), and the clean-up deleted every crash report in `/tmp` | its reports go to `/tmp/codelab`; it passes, and nothing else in `/tmp` is touched |
| The codelab in QNX's official codelabs (qnx/codelabs#146) | a copy ported by hand from the 0.3.0 text, with the paste race | generated from the checked codelab (`tools/codelab_to_claat.py`); claat renders it, 0 warnings, their 41 tests pass; pushed once main has 0.6.3 |

### Added [#added-19]

- `tools/codelab_to_claat.py`, `docs/codelab/claat_head.md` and
  `docs/codelab/README.md`: the claat version of the codelab, written from
  `docs/CODELAB.md` and an opening that only it has.

### Changed [#changed-16]

- Codelab: step 12 exports `SCOREAI_POSTMORTEM_DIR=/tmp/codelab`; step 13
  reads the reports from there with `tail -n 3`, which takes several files;
  the clean-up removes `/tmp/codelab` and the black boxes, nothing else; no
  step is referred to by its number.
- docs/RUNBOOK_QNX.md: what `restart.txt` and `wait.txt` say from 0.6.3 on.

### Fixed [#fixed-9]

- `linux_demo.sh` ran its clean-up under `set -e`, which holds inside a
  trap: a failing `kill` ended it before `rm -rf`. Steps that may fail now
  end in `|| true`, and it removes its black box too.
- The end-to-end test removed only the black boxes of endpoints it listed;
  the service it starts on an unbindable path (to test the start-up
  back-off) opens one before it fails. It now removes every black box under
  its work directory.

## 0.6.4 - 2026-12-13 [#064---2026-12-13]

Protocol 5, unchanged. Theme: nothing waits forever, nothing is left
unsaid. The supervisor now catches a service that hangs while it starts,
`scoreai wait` says at once when what answers cannot be used, the CLI has
real help, and the black box records when a model's input leaves what it
was trained on. Branch `harsh/v0.6.4`.

### Better than 0.6.3 [#better-than-063]

| | 0.6.3 | 0.6.4 |
|---|---|---|
| A supervised service that hangs during start-up (blocked opening its `deploy.conf`) | the supervisor waited forever: still waiting when the test stopped it at 20 s | killed after `SCOREAI_START_MS` (default 10 s), retried with the growing pause, given up on after five (3.5 s with a 300 ms limit) |
| `scoreai wait` against a service of another protocol | 3,008 ms, then "no service answered" | 3 ms: "a service answered ... but cannot be used: client and service speak different protocol versions" |
| A model's input leaving its trained domain, in the black box | not recorded: a post-mortem could not say | a domain event at each change (out, with flags and novelty, and back in), in `scoreai blackbox` and the post-mortem |
| `scoreai help`, `scoreai --help` | "unknown command help" | every command with its arguments |
| `score-aip -h` | options only | also the environment it reads (hang and start-up limits, report directory, group rules) |

### Added [#added-20]

- `SCOREAI_START_MS` (default 10000, 0 = off): the `-W` supervisor kills a
  child that has not beaten this long after its spawn and counts it as a
  start-up failure. The QNX guest script allows 60 s for QEMU without KVM.
- Black box event 6, `domain`: status holds the `SCOREAI_MON_*` flags when
  a session's input went outside its model's trained domain and 0 when it
  came back; `dur_us` the novelty in thousandths of the threshold. Only
  changes are recorded, not every scan.
- `scoreai help` (also `-h`, `--help`); an environment section in
  `score-aip -h` on Linux and QNX.
- `tests/fake_old_service.py`: a stand-in for a service of another
  protocol, for the end-to-end test.
- docs/UPSTREAM.md F11: a proposal that a package may say what its model
  was trained on (not posted).

### Changed [#changed-17]

- `scoreai wait` retries only while the service is unavailable; any other
  answer ends it at once with what the answer was.
- The post-mortem's event lines have room for the longest model name and
  domain detail.
- 448 unit checks (`test_core` 197).

## 0.6.3 - 2026-12-13 [#063---2026-12-13]

Protocol 5, unchanged. Theme: run as written. CI now runs the codelab the
way a reader does, every command in order, and checks every output it
shows. Run that way, it found three bugs in how the service handles its
own crashes, fixed here; measuring the fix found a fourth. Branch
`harsh/v0.6.3`.

### Better than 0.6.2 [#better-than-062]

| | 0.6.2 | 0.6.3 |
|---|---|---|
| Back after a crash, service up 1.5 s (`tools/measure_restart.sh`, 10 crashes, same client) | median 51.0 ms, max 51.4 ms: the supervisor noticed at its next 50 ms poll | median 5.3 ms, max 5.4 ms: SIGCHLD wakes it at once |
| Six crashes in a row, each right after start-up | held back 249, 447, 646, 849 ms, then the supervisor gave up and the service stayed down | back every time, max 5.3 ms; only a service that never comes up is held back and given up on |
| An orderly stop (SIGTERM, Ctrl-C, `slay`) | reported by the next instance as a crash, with a post-mortem file | no report |
| A crash report longer than the status line | cut mid-word in status, the log and the post-mortem file ("last event 502.7 ms be") | whole in the log and the file; whole words and "..." in status |
| The codelab, pasted a step at a time | step 5 fails (the install runs before the service listens); steps 12-13 describe an older demo; outputs from 0.3.0 | 17 command blocks run in CI, 15 of 15 outputs as shown (`make codelab-check`) |
| The domain monitor in the codelab | not covered | step 15: a package with a monitor, `aipkg domain`, an input at 162 km/h flagged, then refused |

### Added [#added-21]

- `scoreai wait [-t s]`: blocks until the service answers (asks every 5 ms,
  gives up after 5 s by default) and prints its version, pid and how long
  it took; the counterpart of QNX's `waitfor`, but it waits for an answer.
  The end-to-end test and the QNX guest script use it instead of fixed
  sleeps; the guest script keeps the resource manager's start-up time in
  `wait.txt`.
- `scoreai perceive -m <package>`: any package that reads the 65-number
  scan and returns the four scores (default `perception`).
- `tools/check_codelab.py` and `make codelab-check`: run
  `docs/CODELAB.md` in one shell and check each output block; a CI step
  after `make test`.
- `tools/measure_restart.sh`: crash a supervised service n times and time
  each restart, with this checkout's client against any service build.
- Codelab step 15, "Tell the platform what your model was trained on";
  `docs/codelab/brake.c` prints the monitor's verdict under the answer.

### Changed [#changed-18]

- The service starts beating only once its endpoint is up (after
  `listen()` on Linux, after `resmgr_attach()` of `/dev/score/aip` on QNX,
  still before the lockdown), so to the supervisor "has beaten" means "was
  serving".
- The `-W` supervisor sleeps in `sigtimedwait()` with SIGCHLD blocked
  instead of polling `waitpid()` every 50 ms; the heartbeat check keeps its
  50 ms period. Its start-up pause is logged ("start-up failure 2 in a
  row; next start in 400 ms").
- Codelab steps 12 and 13 cover the crash and the freeze; step 13 reads
  every report without a pid copied by hand; clean-up is a command block.
- The end-to-end test writes black box reports into its work directory
  (`SCOREAI_POSTMORTEM_DIR`) instead of `/tmp`.
- 442 unit checks (`test_core` 191).

### Fixed [#fixed-10]

- The supervisor treated any child that died within a second of its start
  as a start-up failure, so a service killed 0.4 s after it began serving
  was held back 200 ms or more, and five such crashes made it give up on
  a service that started fine every time. A start-up failure is now a
  child that never beat; without a heartbeat object the old rule applies.
- An orderly stop was reported as a crash: neither service marked its
  black box clean on the way out (Linux returned from `main`, QNX called
  `_exit()` from its SIGTERM handler). Both do now; on QNX inside the
  handler, which is async-signal-safe (one store, no lock).
- The crash summary was formatted into the 128-byte status field and the
  log and the post-mortem file printed that field. The in-flight list
  could also leave half an entry behind; it now counts what does not fit
  ("+2 more").
- `scoreai perceive` with an unknown option printed getopt's warning and
  ran anyway with its arguments shifted; it now prints the usage.

## 0.6.2 - 2026-12-13 [#062---2026-12-13]

Protocol 5, unchanged. Theme: close the gap the monitor found. 0.6.0's
monitor showed that perception 1.0.0 was never trained below 3 m/s, where
the drive spends much of its time; 0.6.2 ships perception 1.1.0, trained
down to standstill, through the same signed lifecycle, with a rollback to
1.0.0. The packages are re-signed with a new development key: trust the new
`models/trust/dev.pub`. Branch `harsh/v0.6.2`.

### Better than 0.6.1 [#better-than-061]

| | 0.6.1 | 0.6.2 |
|---|---|---|
| Brakes missed at creeping speeds (0.5-2.5 m/s, same 5,000 scans) | 28.0%, and every such answer flagged outside the domain | 8.5% with perception 1.1.0, answers inside its domain (0.4% flagged) |
| Brakes missed standing still (0 m/s) | 19.4% | 4.1% |
| At normal speeds (3-35 m/s) | 92.0% right, 10.0% missed | 92.4% right, 9.9% missed: no loss |
| Spray caught by the model's own monitor | 31.5% | 60.9% |
| Getting the better model onto the car | | a signed 1.1.0 package: verified with its monitor, admitted at p99 29 us of its 2 ms budget (model + monitor), activated; a rollback returns 1.0.0 (`demo_odd -P`, in the end-to-end test and the QNX run) |

### Added [#added-22]

- **perception 1.1.0** (`models/src/perception-1.1.0`, package
  `models/packages/perception-1.1.0`): the same network and recipe as 1.0.0
  (150,000 scans, seed 7, 30 epochs) on ego speeds of 0 to 35 m/s; test
  accuracy 0.9226, BRAKE recall 0.8967, SENSOR_FAULT recall 0.9812. Its
  monitor is fitted on its own training stream (speeds -0.09 to 35.09 m/s,
  novelty threshold 0.7894). Rollback floor 1.0.0.
- `tools/train/compare_models.py`: two versions on the same scans per
  condition; `compare-1.0.0.json` next to 1.1.0's weights.
- `demo_odd -P <packages>`: installs 1.1.0, shows the creeping scan inside
  its domain and answered BRAKE (the true label; 1.0.0 said CAUTION and was
  flagged), then rolls back to 1.0.0, which flags it again. The RESULT line
  gains `upgrade`, `inside_1_1`, `right_1_1` and `rolled_back`.

### Changed [#changed-19]

- `train_perception.py --speed-min` (default 3, as for 1.0.0) and
  `speed_range` in `metrics.json`; `fit_monitor.py` fits on the trained
  speeds.
- The packages are rebuilt and re-signed (new development key); 7 manifests
  pass the S-CORE schema.

### Fixed [#fixed-11]

- `perception_data.py` never labelled an obstacle BRAKE at exactly 0 m/s:
  the time to collision was infinite and the update needs it below the
  infinite starting value, so the 6 m rule never ran. It is now a large
  finite number. Neither training stream contains an exact zero, so no model
  changes; evaluations at standstill are now labelled right.

## 0.6.1 - 2026-12-13 [#061---2026-12-13]

Protocol 5, unchanged: 0.6.0 clients and services work with 0.6.1 ones.
Theme: catch a bad monitor at the gate, and count its cost where budgets
are decided. Branch `harsh/v0.6.1`.

### Better than 0.6.0 [#better-than-060]

| | 0.6.0 | 0.6.1 |
|---|---|---|
| A package whose signed monitor does not fit its model (another input size, groups that miss an input, a network of the wrong shape) | verified and activated; failed when the model was first loaded | refused at verification with `INVALID_PACKAGE`, so it can never be activated (`aipkg verify` says `MONITOR_INVALID` before it is even registered) |
| The timing admission of a monitored model | timed the model alone, so a budget had to leave room for the monitor by hand | times the monitor and the model together, as every request runs them: `admitted: p99 39 us within the 50 ms budget; p50 20 us, 300 runs, model + monitor` |
| What a model was trained on | read the bytes of `monitor/domain.aipm` | `tools/aipkg.py domain <package>`: each input group with its unit and trained range, and the novelty threshold |
| Tests | 431 unit checks | 436 unit checks, plus 4 `aipkg` checks |

### Changed [#changed-20]

- **Verification checks the monitor** after the hashes, the aggregate and
  the runtime: it must fit the manifest's single float32 input, with the
  same checks as at load. A package that fails is refused with
  `INVALID_PACKAGE` and its verification record dropped.
  `tests/make_fixtures.py` adds `monitor-mismatch`, signed properly, whose
  monitor says 64 inputs.
- **The timing admission includes the monitor**: each timed run checks the
  input with the package's monitor and runs the model on the checked copy;
  the detail ends with `model + monitor`. A monitor that cannot be loaded
  fails the admission with `INVALID_PACKAGE`.

### Added [#added-23]

- `tools/aipkg.py domain <package>` and monitor checks in
  `aipkg verify` (`read_monitor()`, the same rules as
  `core/aip_monitor.c`); `tests/test_aipkg_monitor.py` in `make test`.
- docs/RELEASING.md: work goes out as 0.6.x patch releases that keep
  protocol 5; the minor and major numbers change only when the team decides.

## 0.6.0 - 2026-12-13 [#060---2026-12-13]

Protocol 5: invoke replies and model statistics carry the operating-domain
monitor's verdict, and requests can ask for the trained domain only. A 0.5
client is refused at connect (`SCOREAI_EVERSION`); upgrade clients and
service together. The packages are re-signed with a new development key:
trust the new `models/trust/dev.pub`. Theme: a model should say when an
input is outside what it was trained on, and the system should act on it.
Branch `harsh/v0.6-domain-monitor`.

### Better than 0.5.0 [#better-than-050]

| | 0.5.0 | 0.6.0 |
|---|---|---|
| An input outside what perception was trained on (ego speed above 35 or below 3 m/s, road edges beyond 8 m) | answered as confidently as any other; at 38.6 m/s it says CLEAR for an obstacle that needs BRAKE, and nothing tells | every answer says whether the input was inside, and what was outside: `ego_speed 38.62 m/s above the trained 35.08`. Caught: 100% of the out-of-range speeds, 96.4% of the wider roads, 31.5% of spray; false alarms on held-out training data 0.1% |
| An application that must not act on such an answer | could not tell | `SCOREAI_F_IN_DOMAIN` per request, or `monitor=enforce` in the model's deployment rule: refused with `SCOREAI_EDOMAIN` before the model runs |
| The drive scenario | 42% of its frames were below the trained speeds, unnoticed; at 23 s the car crawled at 2.4 m/s towards a pedestrian 13 m ahead on a CLEAR from that untrained regime | the dashboard shows the verdict; outside the domain a CLEAR needs a fixed lane rule on the scan: 111 frames held, no collision |
| Getting the QNX run right the first time | the runbook | `scripts/qnx_run.sh doctor` checks the computer first, `ACCEL=kvm` for timings close to hardware, and the eight rarest QNX calls checked against their 8.0 reference pages |
| Tests | 339 unit checks | 431 unit checks; the C monitor cross-checked against its Python reference; `demo_odd`; the drive's monitor checks |

### Added [#added-24]

- **Operating-domain monitor** (`core/aip_monitor.c`, AIPM v1 in
  docs/FORMATS.md). A package may carry `monitor/domain.aipm`, listed and
  hashed in the signed manifest like the model. It holds the trained bounds
  of every input (groups say where 0 means "no reading") and a small novelty
  network, an autoencoder run by the native MLP runtime; its reconstruction
  error over the readings, divided by the threshold fitted on the training
  data, is the novelty score. The service checks every request to such a
  model before the model runs, on a private copy of the input, and runs the
  model on that copy. The reply carries flags, the novelty score and a
  detail naming the first value outside. The service counts checked,
  outside the bounds, novel and refused per model; `scoreai models`, the
  model statistics and the QNX status file show them. A monitor that does
  not fit the model's input stops the load.
- **`SCOREAI_F_IN_DOMAIN` and `monitor=enforce`**: refuse an input outside
  the trained domain (`SCOREAI_EDOMAIN`, the model does not run) per request
  or for every client of a model. `scoreai perceive -s` uses it.
- **The perception monitor** (`tools/train/fit_monitor.py`): fitted on the
  model's own training stream (150,000 scans, seed 7), with bounds widened
  by 0.25% of each input's span and the novelty threshold at the 99.9th
  percentile. `models/src/perception-1.0.0/monitor.json` measures it with
  the real model on 5,000 scans per condition:

  | condition | bounds | novelty | either | model right | missed brake |
  |---|---|---|---|---|---|
  | in-domain (held out) | 0.0% | 0.1% | 0.1% | 92.0% | 10.0% |
  | motorway 36-45 m/s | 100% | 0.0% | 100% | 89.8% | 10.1% |
  | creeping 0.5-2.5 m/s | 100% | 0.2% | 100% | 84.1% | 28.1% |
  | wide road, edges 9-12 m | 96.4% | 3.4% | 96.4% | 79.6% | 13.4% |
  | tunnel walls 2.2-3.5 m | 0.0% | 0.1% | 0.1% | 37.7% | 2.2% |
  | spray, 10-30% of beams | 0.0% | 31.4% | 31.5% | 70.7% | 9.8% |

- **`demo_odd`**: six real scans from the training generator
  (`demo/odd_scans.h`, written by `tools/train/make_odd_scans.py` with the
  true label and the verdict computed offline): the service's verdict must
  match the offline one for every scan; the motorway scan is refused with
  `SCOREAI_F_IN_DOMAIN`; the counters. It runs in the end-to-end test and on
  the QNX target.
- **The drive acts on the verdict.** Outside the trained domain a CLEAR is
  not used alone: the car may move only if a fixed rule on the scan finds
  no return in its lane within 20 m, else it eases off and holds; CAUTION
  and BRAKE are followed as given. The trace carries the verdict per frame,
  the dashboard shows it, and `check_drive.py --monitor` checks that no
  out-of-domain CLEAR moved the car towards an obstacle in its lane.
- **`scripts/qnx_run.sh doctor`**: checks the SDP (headers say 8.x, qcc
  builds an x86_64 program), libsecpol, libslog2, libsocket, tracelogger,
  QEMU, KVM, mtools, the image, python3-cryptography and free space, each
  with its fix. `ACCEL=kvm` runs the guest on the real CPU; the accelerator
  is written to `target.txt`. The runbook starts with the six commands a
  helper runs.
- **Prototype check** (docs/AUDIT.md): libsecpol, `ConnectClientInfoAble()`,
  `procmgr_ability_create()`/`lookup()` and the shared-memory handles checked
  against their QNX SDP 8.0 reference pages, with how the code reads each
  result.

### Changed [#changed-21]

- **Protocol 5** (`AIP_PROTO_VERSION`): monitor fields in the invoke reply
  (synchronous, QM and the QNX asynchronous path) and in the model
  statistics; `AIP_INV_IN_DOMAIN`.
- The packages are rebuilt and re-signed (new development key); the
  committed fixtures gain `bad/bad-monitor` and `stub-timed-1.0.0`.
- `perception_data.make_sample()` takes the speed range, road edges and
  spray as parameters; with the defaults the training stream is
  bit-identical (checked by hash).

### Known limits [#known-limits]

- Tunnel walls 2.2 to 3.5 m away are not caught (0.1%), although the model
  is wrong on 62% of those scans, mostly false brakes (19.4%): every value
  is inside its trained range and the novelty network reconstructs walls
  well. Input-space Mahalanobis distance, a PCA residual, softmax
  confidence, energy and a feature-space Mahalanobis distance caught at most
  6.6%. Catching them needs an explicit road-geometry attribute.

## 0.5.0 - 2026-12-13 [#050---2026-12-13]

Protocol 4: package replies carry a detail. A 0.4 client is refused at its
first request (`SCOREAI_EVERSION`); upgrade clients and service together.
Theme: refuse what cannot work on this computer, and tell the safety loop
at once when something fails. Branch `harsh/v0.5-automotive`.

### Better than 0.4.0 [#better-than-040]

| | 0.4.0 | 0.5.0 |
|---|---|---|
| A signed model that is too slow for this computer | activated; misses its deadlines from the first frame | measured on activation and refused (`BUDGET_EXCEEDED`, p99 8 to 16 ms against 2 ms for perception-xl); the active version stays |
| The safety loop learns that the service died | when its next call fails, up to a period later | at once: a QNX `_PULSE_CODE_COIDDEATH` pulse names the connection (Linux reference: `POLLHUP` within 2 ms) |
| What a package operation says | an error name | the error name and what the service measured or found (`scoreai_pkg_detail()`) |
| `scoreai pkg activate` of a refused version | printed `OK` (with exit status 3) | prints the refusal |
| Tests | 322 unit checks, 8 parser tests | 339 unit checks, 8 parser tests, timing admission end to end, `demo_death` |

### Added [#added-25]

- **Timing admission.** A deployment rule can give a model `budget_us`.
  Activating a version first runs it on this computer, outside the core
  lock: warm-up, then up to 300 timed runs (1 s at most, 20 at least,
  stopping early when the median is already over) on a zero input of the
  manifest's size. If the p99 is over the budget, activation is refused
  with `BUDGET_EXCEEDED` and the active version stays; a budget that cannot
  be checked fails closed. perception has `budget_us=2000` (it measures
  about 30 us here). `tools/make_xl_package.py` makes perception-xl, an
  8.5-million-parameter network, to show a refusal; the QNX run shows it
  too (`admission.txt`), and the QNX status file has the latest admission.
- **Death notice.** `scoreai_connection_fd()` returns the connection's
  descriptor: on QNX the connection ID that a channel created with
  `_NTO_CHF_COID_DISCONNECT` receives in a `_PULSE_CODE_COIDDEATH` pulse
  when the service's channel is destroyed; on Linux a socket that `poll()`
  reports with `POLLHUP`. `demo_death` kills the service between two ticks
  of a 50 Hz loop and checks that the loop is told before its next tick and
  that perception answers again after the restart.
- **Protocol 4**: `detail` in package replies, read with
  `scoreai_pkg_detail()`; the CLI prints it.
- Upstream finding F10 (not posted yet): activation should be able to
  refuse a version that fails a deployment-defined check such as a timing
  budget on the target.

### Changed [#changed-22]

- `scoreai pkg install` activates before it approves, so a version refused
  at activation never becomes a known-good one.

### Fixed [#fixed-12]

- `scoreai pkg verify`, `activate` and `approve` printed `OK` for a refused
  operation (the exit status was right): the error code was read before the
  call, because C leaves argument order unspecified.
- `scoreai pkg` left its connection open on every error path; LeakSanitizer
  turned a refused install into exit status 1 in the ASan job.

## 0.4.0 - 2026-12-13 [#040---2026-12-13]

Protocol 3, unchanged: 0.3 clients and services work with 0.4 ones. Theme:
catch the failures a crash test misses, and let the QNX kernel check our
timing claims. Branch `harsh/v0.4-automotive`.

### Better than 0.3.0 [#better-than-030]

| | 0.3.0 | 0.4.0 |
|---|---|---|
| The service hangs (stopped, deadlocked) | its clients stay blocked, on QNX even past their deadlines, until someone notices | the supervisor sees the heartbeat stop and restarts it after 500 ms; the same session answers again after 0.55 s (Linux, `demo_restart`); the black box says it hung |
| Evidence for the timing claims | the service's own measurements; a kernel trace that could stop early and that nobody read | the kernel's trace of the whole 2 s window, with each request's client named; `kernel_trace.py` reports blocked time, preemptions and LLM CPU placement from kernel timestamps |
| Known defects from static analysis | not looked for | 5 found and fixed, 1 reviewed as a false positive (docs/AUDIT.md) |
| Hostile messages the service has survived under ASan and UBSan | 1,500 (`make test`) | 200,000 (audit) plus 1,500 in every `make test` |
| Upstream | a review comment on S-CORE PR #19 | fixes for three findings in ai_platform#34; the codelab in QNX's official codelabs (qnx/codelabs#146) |
| Tests | 322 unit checks | 322 unit checks, 8 kernel-trace parser tests, a hang phase in `demo_restart` |

### Added [#added-26]

- **The kernel's own record** (QNX): the service names each request's client
  (pid and tid) and each deadline unblock in the kernel trace, and a status
  request emits an identity event. The QNX run captures 2 s of the benchmark
  with `tracelogger` and `tools/kernel_trace.py` reads back, from kernel
  timestamps alone, how long each perception client was blocked, whether
  anything preempted its request, which CPUs the LLM workers ran on and CPU
  time by role, with a timeline (`kernel_trace.md`, `kernel_trace.svg`).
- **Alive supervision**: a frozen or deadlocked service is now caught, not
  only a dead one. The service beats every 50 ms into shared memory the `-W`
  supervisor created (only while its core's lock is not stuck); after
  `SCOREAI_HANG_MS` (default 500 ms) without a beat the supervisor kills and
  restarts it, which on QNX also releases clients a frozen server would hold
  past their deadlines. The black box reports `hung, no heartbeat for N ms`.
  `scoreai freeze` shows it; `demo_restart` now also freezes the service and
  checks that the same session answers again (Linux: 0.55 s).
- **Audit** (docs/AUDIT.md): gcc `-fanalyzer`, clang's analyzer and cppcheck
  over every source of ours, 200,000 hostile messages against an ASan and
  UBSan build, and a check that every QNX API the docs name is in the code.
- Upstream contributions, tracked in docs/UPSTREAM.md: fixes for findings F1,
  F7 and F9 in the Eclipse S-CORE model package draft ([eclipse-score/ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34)), and the
  codelab in QNX's official codelabs format ([qnx/codelabs#146](https://github.com/qnx/codelabs/pull/146)).

### Fixed [#fixed-13]

- Five small robustness bugs found by the audit: the supervisor could spawn a
  NULL path with an empty argument list, the Linux server read
  `SCOREAI_SOCKET` twice, `demo_mixed` used two unchecked allocations,
  `demo_drive` could join threads it never started, and `scoreai perceive`
  could read scores the service did not send.
- The QNX run's trace capture could stop before its 2 s were up (tracelogger's
  default of 32 buffers); it now logs the whole window.
- README and the Devpost text still gave 0.2.0's unit-check count (297);
  0.3.0 has 322.

## 0.3.0 - 2026-12-13 [#030---2026-12-13]

Protocol 3. Theme: survive failures, and keep QM software out of the safety
path. Merged from `harsh/v0.3-automotive` (PR #58).

### Better than 0.2.0 [#better-than-020]

| | 0.2.0 | 0.3.0 |
|---|---|---|
| The service crashes | clients get errors until someone restarts it | its supervisor restarts it; clients reconnect and keep their session handles; answers resume after 6 ms (Linux, `demo_restart`) |
| Finding out why | nothing left behind | the black box names the dead pid, how it died and the requests in flight; a post-mortem file has every event |
| Who may open a safety model | any client with the load permission | only clients holding `scoreai/safety`, a custom ability the QNX kernel checks per process |
| What a compromised service could do | everything its user can | 30 abilities (spawn, fork, physical memory, I/O, interrupts, path space, setuid...) denied and locked after start-up (QNX) |
| A client and service from different releases | structs silently misread | refused at connect with `SCOREAI_EVERSION` |
| A 50 Hz loop and the LLM in one thread | not possible | LLM results arrive as pulses on the loop's channel (QNX) |
| The LLM and the safety path on separate CPUs | no | QM workers pinned with a runmask (`-Q cpu=1`) |
| Unit checks / demos in the QNX run | 297 / 10 | 322 / 13 |

### Added [#added-27]
- **Supervisor** (`score-aip -W`, `core/aip_supervise.c`): runs the service
  as a child and restarts it when it dies; status, the CLI and
  `/dev/score/status` report supervision and restarts.
- **Reconnect in the client library**: a call that finds the service gone
  returns the new `SCOREAI_EUNAVAIL` at once; the next call reopens it and
  replays every session's load, so handles stay valid.
  `scoreai_reconnects()` counts it.
- **`demo_restart`**: SIGKILL the service while perception runs at 200 Hz
  and measure the gap (Linux: 6 ms).
- **Crash test in the drive scenario** (`demo_drive -K t`): the dashboard
  shows the kill, the recovery time and the fail-safe frames (Linux: back in
  30 ms, one frame, no miss, no collision). `scoreai crash` does the same on
  demand in the live demo.
- **Where the time goes**: each answer split into time in the model and the
  trip through the service (Linux: 14 us and 58 us at the median).
- **Priority-inheritance mutexes** for the core and the metrics (QNX's
  default, now asked for explicitly so Linux does it too).
- **Asynchronous requests (QNX)**: `scoreai_invoke_async()` returns a
  ticket at once; the end of the request is a pulse of a secure event the
  library registered with `MsgRegisterEvent()`, with the ticket as its value;
  `scoreai_collect()` fetches the result. `demo_async` runs a 50 Hz safety
  loop and two LLM requests on one thread, on a channel with
  `_NTO_CHF_FIXED_PRIORITY`.
- **Spatial isolation**: `-Q cpu=N` confines the QM (LLM) workers to CPU N
  with a `ThreadCtl()` runmask on QNX (thread affinity on Linux); the QNX run
  and live demo use CPU 1, leaving CPU 0 to the safety path.
- **Version handshake and one version source**: the version lives only in
  `include/scoreai_version.h`; every connection starts with a HELLO in which
  client and service compare protocol versions, also after a reconnect.
  `scoreai_version()`, `scoreai_server_version()`, `scoreai version`,
  `score-aip -V` print it.
- **Black box**: a 64-entry, lock-free ring of the service's events in a
  named shared-memory object that outlives the process. The next instance
  reports what a crashed one was doing (`scoreai status`, `/dev/score/status`:
  "last crash") and writes `/tmp/scoreai-postmortem-<pid>.txt`.
  `scoreai blackbox` reads the ring at any time, even after a crash.
- **Safety lane gate**: on QNX a custom ability, `scoreai/safety`, created
  with `procmgr_ability_create()` and checked on every safety-domain load
  with `ConnectClientInfoAble()`; on Linux a group
  (`SECPOL_scoreai_safety_GID`). `demo_safety_gate` shows a child that drops
  the ability being refused perception while it still gets the planner, and
  failing to take the ability back.
- **Lockdown (QNX)**: after start-up one `procmgr_ability()` call denies and
  locks 30 abilities the running service never needs again.
- **Releases**: `make version`, `make dist` (source and binary tarballs with
  SHA-256 sums), `tools/check_version.sh` (header, changelog, binaries and
  tag agree; part of `make test`), a release workflow that builds, tests and
  publishes a GitHub release for every `v*` tag, and [RELEASING.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/RELEASING.md).

### Changed [#changed-23]
- e2e, the QNX run, the Linux demo and the QNX live demo start the service
  supervised. The QNX run saves the live status file mid-drive, crashes the
  service at 38 s and runs `demo_restart` last.
- The Pages workflow skips its deploy until Pages is enabled.
- Protocol 2 to 3: HELLO command; the status message carries the version,
  the safety lane, the abilities locked and the last crash.
- The supervisor passes the exit signal or status of a dead service to the
  next one (`SCOREAI_LAST_EXIT`), for the black box report.
- `demo_restart` keeps planner requests running on a second connection when
  it kills the service and checks that the black box names the one cut off.
- The changelog follows Keep a Changelog, with compare links per release.

### Fixed [#fixed-14]
- `score-aip -V`, the status file header and `scoreai status` printed
  `0.2.0` from three hard-coded strings; they read the version source now.
- Black box (found by ThreadSanitizer in CI before release): when the ring
  went round while a writer was preempted, a second writer could fill the
  same slot. A busy flag per slot makes the later writer drop its event.

### Security [#security]
- QM clients can no longer open safety-domain models without the safety
  ability (QNX) or group (Linux): an infotainment app could otherwise take
  the safety model's sessions or hold its runtime.
- The QNX service runs with 30 abilities denied and locked after start-up.

### Upgrade notes [#upgrade-notes]
- Client and service must both be 0.3.x. A 0.3 client refuses a 0.2 service
  at `scoreai_open()` with `SCOREAI_EVERSION`; a 0.2 client against a 0.3
  service fails at its first status call. Rebuild against the new headers:
  the status structs grew.
- On QNX, a non-root client that opens safety-domain models needs
  `scoreai/safety`: grant it in the security policy, or keep it across
  `setuid()` with `procmgr_ability()` (see `demo_secpol`).

### Tested [#tested]
- `make test` (322 unit checks, end-to-end with every demo, the drive
  scenario with its crash test), `make sanitize`, `make tsan`,
  `make qnx-check`, locally and in GitHub Actions.

## 0.2.0 - 2026-12-13 [#020---2026-12-13]

Protocol 2. Merged from `harsh/v0.2-automotive` (PR #57).

A rewrite around the Eclipse S-CORE AI Platform: real models, the package
lifecycle, criticality domains, and QNX mechanisms used the way QNX intends.

### Added [#added-28]
- **Core** (`core/`): connections, sessions, signed models, jobs; safety jobs
  inline at the client's priority, QM jobs on budgeted workers; cancellation
  by key; per-model metrics.
- **Package store** (`core/aip_pkg.c`): S-CORE PR #19 manifest and lifecycle
  (register, verify, activate, approve, rollback, load), Ed25519 + SHA-256,
  BOM coverage, signed rollback floor.
- **Runtimes**: native MLP (AIPW v1) and native tiny Llama (AIPL v1) with
  deadline checks per layer and per token and partial results.
- **Models**: perception classifier (0.9215 accuracy) and planner LLM
  (0.984 action accuracy), training scripts, signed packages, hostile test
  packages.
- **QNX** (`os/qnx/`): resource manager with deferred `MsgReplyv()`,
  unblock-pulse cancellation, attribute unlock, OCB-to-connection map;
  libsecpol permissions; `SCHED_SPORADIC` QM workers; `trace_logi()` events;
  `devctlv()` + `TimerTimeout()` client; shared-memory handles;
  `/dev/score/status` read handler (`cat` the live service); slogger2 log.
- **CPU accounting**: CPU time per request and per model from the per-thread
  CPU clock, in replies, `scoreai models`, `scoreai plan`,
  `/dev/score/status` and the drive dashboard (QNX 8.0's replacement for
  adaptive partitioning budgets is sporadic scheduling plus these clocks).
- **demo_budget**: the LLM's CPU share, alone and with a priority-5 hog on
  every CPU, from the per-thread CPU clocks. On QNX it checks that the share
  under the hogs is close to the sporadic budget; on Linux it shows the LLM
  starved instead (8% of a core, the real-time throttling remainder).
- **Drive demo decisions**: fast attack, slow release. A more severe class
  acts on the first frame, a milder one after 500 ms of agreement, and the
  car resumes speed only 2 s after a warning (like ACC). Decision changes in
  the 42 s run fell from 63 to 20; the trace records both `cls` and `raw`.
- **Priority proof**: every reply says which priority the request ran at
  inside the service (`sched_curpriority` on QNX); `/dev/score/status` and
  `scoreai models` show `PRIO` and `FROM`; `demo_priority` checks on QNX that
  each request ran at its client's priority.
- **Linux** (`os/linux/`): development server and transport with the same
  contract.
- **Demos**: lifecycle, deadline, priority, shared memory, stress, fuzz (both
  transports), mixed benchmark, access control, and the live drive scenario
  with terminal and browser dashboards (served from the target).
- **Tests and CI**: 297 unit checks, end-to-end suite, drive-scenario checker,
  sanitizers, stub QNX sysroot with `make qnx-check`, GitHub Actions; Pages
  workflow for a replay page.
- **Scripts**: `scripts/qnx_run.sh build|test|live|all`, `scripts/linux_demo.sh`.
- **Docs**: README, architecture, S-CORE mapping, QNX runbook, codelab,
  formats, results, security, policy example, Devpost text, video script,
  roadmap, upstream review with nine findings.

### Fixed (found during this work) [#fixed-found-during-this-work]
- Linux server: use-after-free when a client disconnects at once, and a
  non-atomic shutdown flag (both found by ThreadSanitizer); a connection leak
  when the executor thread cannot start.
- demo_mixed: non-atomic stop flag (ThreadSanitizer).
- Package registration: a tampered or unverifiable first upload could block
  the genuine package (store poisoning, squatting); identity now binds to an
  authentic copy only, and re-registering repairs a damaged store.
- Build: header dependencies are tracked, so a changed struct can no longer
  leave stale objects.
- `scoreai plan` printed a stray ` ...` line when the deadline left no text
  (found while re-running the codelab).

### Removed [#removed]
- v0.1 sources: single-model manager, placeholder ONNX backend, the secpol
  call with the wrong signature, unwired shared-memory code, the QPLMS stub.

### Tested [#tested-1]
- Linux: `make test`, `make sanitize`, `make tsan`, `make qnx-check`, all
  green locally and in GitHub Actions.
- QNX: `scripts/qnx_run.sh test` on QEMU, results under `results/qnx-*`.

## 0.1.0 - 2026-12-12 [#010---2026-12-12]

No protocol version yet. Build Day: Dhairya's first implementation, a
single-threaded resource manager that became the thread-pooled service
below. Entries in the order they were merged.

#### 1. Initial commit [#1-initial-commit]
- **Commit:** 1e5c054
- **What:** Empty repo with Apache-2.0 license and README
- **Created by:** Dhairya (manual on GitHub)

#### 2. Core AI Platform service [#2-core-ai-platform-service]
- **Issues:** #1–#8 (API, resmgr, model manager, stub, secpol, client, demos, build)
- **Commit:** fb46850
- **PR:** First push (all issues closed together)
- **What:** Complete first implementation — 19 files, ~1900 lines
  - scoreai.h: public API with 8 error codes
  - aip_proto.h: 8 devctl commands
  - main.c: single-threaded resource manager
  - aip_model.c: model manager with mutex
  - aip_secpol.c: secpol via dlopen
  - backend_stub.c: configurable delay stub
  - scoreai.c: client library with TimerTimeout
  - demo_deadline.c, demo_secpol.c, demo_priority.c
  - Makefile for qcc (x86_64 + aarch64le)
- **Issue:** Service crashed on first connect (SIGSEGV) → see #15

#### 3. Fix SIGSEGV — flatten resmgr [#3-fix-sigsegv--flatten-resmgr]
- **Issue:** #15
- **Branch:** (direct fix)
- **PR:** #15, merged
- **Commit:** b2c0d80
- **What:** Removed custom OCB allocator and iofunc_mount_t.
  Replaced with flat resmgr pattern (global g_ctx, single devctl handler).
  Added `mkdir("/dev/score", 0755)` before `resmgr_attach`.
- **Root cause:** Custom OCB allocation with _RESMGR_FLAG_SELF and static
  connect funcs was incompatible with the iofunc defaults.
- **Tested:** Service starts and runs in QEMU. demo_deadline Tests 1-2 pass.
- **Bug found:** Deadline takes 2.2s instead of 200ms (single-threaded server
  can't process unblock pulse while invoke is running)

#### 4. Thread pool + real deadline cancellation [#4-thread-pool--real-deadline-cancellation]
- **Issue:** #13
- **Branch:** issue-13/real-deadline-cancel
- **PR:** #16, merged (squash)
- **Commit:** 41da1bd
- **What:**
  - Thread pool (2–8 workers via thread_pool_create)
  - io_funcs.unblock handler: cancel by rcvid
  - invoke_rcvid field in model slot for unblock lookup
  - aip_model_cancel_by_rcvid() function
  - Atomic stats counters
  - Async-signal-safe shutdown handler
  - scripts/qemu_test.sh for automated testing
- **Result:** 2000ms model with 200ms deadline → cancelled at 208ms (was 2.2s)
- **Tested:** QEMU x86_64, demo_deadline all tests pass

#### 5. Red-team pass 1 — input validation, ownership, secpol [#5-red-team-pass-1--input-validation-ownership-secpol]
- **Issue:** #17
- **Branch:** issue-17/red-team-1
- **PR:** #18, merged (squash)
- **Commit:** f0e592e
- **What:**
  - devctl handler validates msg->i.nbytes against struct size
  - Per-process model ownership (owner_pid from _msg_info.pid)
  - -s flag for strict secpol (fail-closed)
  - aip_model_cancel holds lock across backend call (fix use-after-free)
  - Stub delay clamped 0–10000ms
  - Reject empty name/path at load
  - Atomic loads for STATUS counters
  - demo_fuzz.c: 2000-request fuzz + cross-process ownership test
- **Bug found during testing:** memset(&msg->o) clobbers the devctl data area
  because input/output overlay. Fixed by removing the memset.
- **Bug found:** Cross-process ownership check passes (EPERM returned via data
  field, but __DIOT direction means client never reads the data back).
  Workaround: return EPERM directly from the devctl handler.
- **Tested:** QEMU x86_64, all 7 fuzz checks pass

#### 6. Sealed shared memory [#6-sealed-shared-memory]
- **Issue:** #10
- **Branch:** issue-10/sealed-shm
- **PR:** #19, merged (squash)
- **Commit:** b7f6509
- **What:**
  - aip_shm.h + aip_shm.c: alloc, seal, revoke, free
  - QNX path: shm_create_handle + mprotect(PROT_READ) + shm_revoke
  - POSIX fallback: shm_open + mprotect
  - demo_shm.c: full lifecycle demo
  - Max buffer 64 MiB
- **Tested:** QEMU x86_64, demo passes, data integrity verified after seal

#### 7. QPLMS crash recovery [#7-qplms-crash-recovery]
- **Issue:** #11
- **Branch:** issue-11/qplms
- **PR:** #20, merged (squash)
- **Commit:** 868192a
- **What:**
  - aip_qplms.h + aip_qplms.c: register, heartbeat, unregister via dlopen
  - Wired into main.c startup and shutdown
  - Graceful fallback when QPLMS absent
- **Tested:** QEMU x86_64, service logs "QPLMS not available" and runs fine

#### 8. README update with real output [#8-readme-update-with-real-output]
- **Issue:** #14 (partial)
- **Branch:** issue-14/readme-update
- **PR:** #41, merged (squash)
- **Commit:** aeb5012
- **What:** Real captured QEMU output for deadline, fuzz, SHM demos.
  Architecture diagram updated. QNX feature table with correct file paths.
  Full 26-file project structure. qemu_test.sh usage.
- **Tested:** N/A (documentation only)

#### 9. STATUS counters + version flag [#9-status-counters--version-flag]
- **Issue:** #42
- **Branch:** issue-42/red-team-2
- **PR:** #43, merged (squash)
- **Commit:** 2fd0d0c
- **What:**
  - STATUS now counts busy model slots for active_invokes (was always 0)
  - -V flag prints version
- **Tested:** Build only (small change)

#### 10. Architecture doc update [#10-architecture-doc-update]
- **Branch:** issue-14/arch-update
- **PR:** #44, merged (squash)
- **Commit:** 25e1aca
- **What:** Full rewrite of ARCHITECTURE.md with deadline cancel sequence,
  thread pool config, 3-layer security, sealed SHM, threat model.

#### 11. Devpost text + video script [#11-devpost-text--video-script]
- **Issue:** #14
- **Branch:** issue-14/devpost-text
- **PR:** #51, merged (squash)
- **Commit:** c11ce3f
- **What:** docs/DEVPOST.md (full submission text) and docs/VIDEO_SCRIPT.md
  (3-minute video script with terminal demo flow)

#### 12. ONNX Runtime backend + hardening + CLI [#12-onnx-runtime-backend--hardening--cli]
- **Issue:** #9
- **Branch:** issue-9/onnx-backend
- **PR:** #52, merged (squash)
- **Commit:** 7eca06b
- **What:**
  - backend/backend_onnx.c: dlopen-based ORT backend with cancel
  - NULL checks on every calloc (model manager, stub, client)
  - next_id overflow guard (wrap at UINT32_MAX)
  - scripts/install.sh: one-command build/test/status
  - Makefile fixed after scheduled task corruption
- **Tested:** QEMU x86_64, all demos pass

#### 13. Blue-team stress test + devctl direction fix [#13-blue-team-stress-test--devctl-direction-fix]
- **Issue:** #53
- **Branch:** issue-53/stress-test
- **PR:** #54, merged (squash)
- **Commit:** 3a97738
- **What:**
  - demo_stress.c: 11-point stress test (slot exhaustion, rapid cancel x10,
    double unload, cancel-when-idle, expired deadline, counters)
  - **CRITICAL FIX:** AIP_CMD_UNLOAD/CANCEL/BUF_FREE changed from __DIOT to
    __DIOTF. The old direction flag meant devctl never copied the result
    field back to the client. Every unload and cancel silently returned
    success regardless of the actual result.
- **Tested:** QEMU x86_64, stress 11/11, fuzz 7/7, deadline 3/3 — ALL PASS

[Unreleased]: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/compare/v0.5.0...HEAD
[0.5.0]: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/compare/v0.3.0...v0.4.0
[0.3.0]: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/DhairyaPatel-Devloper/score-aip-qnx/releases/tag/v0.1.0

---

*From [docs/CHANGELOG.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/CHANGELOG.md) in the repository.*