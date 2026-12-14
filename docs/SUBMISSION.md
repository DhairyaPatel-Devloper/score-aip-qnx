# Submission checklist

Deadline: **15 December 2026, 2:00 pm ET** (16 December, 00:30 IST). Judging
runs 15 to 29 January 2027. Category: **Automotive & Mobility**.

Each step says who does it and how long it takes. Steps 4 and 6 can be done
from a phone.

## 1. Tag the releases (Harsh or Dhairya, 5 minutes)

- Done: every release is merged. PR #61 (0.5.0), then on 14 Dec PRs #62
  to #81 (0.6.0 to 0.6.19) in order, each with its own merge commit; since
  then each patch release is merged once its CI passes (0.6.20 in PR #82,
  0.6.21 in PR #83, 0.6.22 in PR #85).
  The `harsh/*` branches stay, so the tag commands below work as written.
- Then tag from a laptop. Each release commit keeps its own tag; push at
  most three tags at once, or GitHub starts no workflow for them:
  `git fetch origin '+refs/heads/harsh/*:refs/remotes/origin/harsh/*' && git tag -a v0.5.0 ba39b8f -m "score-aip 0.5.0" && git tag -a v0.6.0 db8c071 -m "score-aip 0.6.0" && git tag -a v0.6.1 origin/harsh/v0.6.1 -m "score-aip 0.6.1" && git push origin v0.5.0 v0.6.0 v0.6.1`
  then `git tag -a v0.6.2 origin/harsh/v0.6.2 -m "score-aip 0.6.2" && git tag -a v0.6.3 origin/harsh/v0.6.3 -m "score-aip 0.6.3" && git tag -a v0.6.4 origin/harsh/v0.6.4 -m "score-aip 0.6.4" && git push origin v0.6.2 v0.6.3 v0.6.4`
  then `git tag -a v0.6.5 origin/harsh/v0.6.5 -m "score-aip 0.6.5" && git tag -a v0.6.6 origin/harsh/v0.6.6 -m "score-aip 0.6.6" && git tag -a v0.6.7 origin/harsh/v0.6.7 -m "score-aip 0.6.7" && git push origin v0.6.5 v0.6.6 v0.6.7`
  then `git tag -a v0.6.8 origin/harsh/v0.6.8 -m "score-aip 0.6.8" && git tag -a v0.6.9 origin/harsh/v0.6.9 -m "score-aip 0.6.9" && git tag -a v0.6.10 origin/harsh/v0.6.10 -m "score-aip 0.6.10" && git push origin v0.6.8 v0.6.9 v0.6.10`
  then `git tag -a v0.6.11 origin/harsh/v0.6.11 -m "score-aip 0.6.11" && git tag -a v0.6.12 origin/harsh/v0.6.12 -m "score-aip 0.6.12" && git tag -a v0.6.13 origin/harsh/v0.6.13 -m "score-aip 0.6.13" && git push origin v0.6.11 v0.6.12 v0.6.13`
  then `git tag -a v0.6.14 origin/harsh/v0.6.14 -m "score-aip 0.6.14" && git tag -a v0.6.15 origin/harsh/v0.6.15 -m "score-aip 0.6.15" && git tag -a v0.6.16 origin/harsh/v0.6.16 -m "score-aip 0.6.16" && git push origin v0.6.14 v0.6.15 v0.6.16`
  then `git tag -a v0.6.17 origin/harsh/v0.6.17 -m "score-aip 0.6.17" && git tag -a v0.6.18 origin/harsh/v0.6.18 -m "score-aip 0.6.18" && git tag -a v0.6.19 origin/harsh/v0.6.19 -m "score-aip 0.6.19" && git push origin v0.6.17 v0.6.18 v0.6.19`
  then `git tag -a v0.6.20 origin/harsh/v0.6.20 -m "score-aip 0.6.20" && git tag -a v0.6.21 origin/harsh/v0.6.21 -m "score-aip 0.6.21" && git tag -a v0.6.22 origin/harsh/v0.6.22 -m "score-aip 0.6.22" && git push origin v0.6.20 v0.6.21 v0.6.22`
  (for a later patch release, tag its branch head the same way). The
  explicit fetch also works in a clone made with `--single-branch`. Claude
  rehearsed every tag with `tools/release_dry_run.sh` on 13 Dec (build,
  version check, tarballs, notes): every one ready; rehearse each later
  one the same way before pushing it (CI now rehearses every push). Each tag
  starts the release workflow: it runs the tests, checks that the tag, the
  version header and the changelog agree, and publishes the release with
  the changelog notes, the source and Linux tarballs and their SHA-256
  sums. If it does not start: Actions → release → Run workflow → the tag.
- The codelab in QNX's official codelabs is updated from the checked one:
  Claude has two commits ready on Harsh's fork (`harshbhx/codelabs`, branch
  `add-safety-ai-llm-codelab`), regenerated from 0.6.19 and checked with
  claat and that repository's 41 tests. Pushing them updates
  qnx/codelabs#146; they wait for Harsh's OK.
- Optional, the earlier releases (four tags: push them in two goes):
  `git tag -a v0.1.0 9df4c97 -m "score-aip 0.1.0" && git tag -a v0.2.0 50cc899 -m "score-aip 0.2.0" && git tag -a v0.3.0 5fa9f59 -m "score-aip 0.3.0" && git tag -a v0.4.0 872d133 -m "score-aip 0.4.0" && git push origin v0.1.0 v0.2.0 && git push origin v0.3.0 v0.4.0`

## 2. The QNX run (Dhairya, 30 to 40 minutes)

```sh
source ~/qnx800/qnxsdp-env.sh
git pull
scripts/qnx_run.sh doctor     # fix whatever it lists; ACCEL=kvm if it says KVM is usable
scripts/qnx_run.sh all
```

This is the step the judges need most: the rules ask for proof that the
project genuinely builds for or runs on QNX 8.0, and the video must show it
running there. Run it on main (`git checkout main && git pull`): since
14 Dec it holds every release.

Check (details in docs/RUNBOOK_QNX.md, "What good looks like"):

- `summary.txt`: every step `rc=0`.
- `results.txt`: the `demo=drive` line has `misses=0 collisions=0`.
- `kernel_trace.md`: perception requests found, "No preemption" (or a short
  list), and the LLM workers kept on CPU 1.
- `restart.txt`: the crash and the hang, each "back after ... ms".
- `admission.txt`: perception-xl refused with `BUDGET_EXCEEDED`.
  `death.txt`: `demo_death: PASS`. `odd.txt`: `demo_odd: PASS`, `agree=6`.
- `safety_gate.txt`: PASS. `status.txt`: the `Lockdown` line.

Then:

```sh
python3 tools/compare_results.py results/linux-20261213 results/qnx-*/ --write docs/RESULTS.md
git checkout -b dhairya/qnx-results
git add results/qnx-* docs/RESULTS.md && git commit -m "results: QNX 8.0 run in QEMU"
git push -u origin dhairya/qnx-results     # open a PR and merge it
```

If anything fails, send `console.log`, `build.log` and `summary.txt`.

Optional: `make qnx && make dist TARGET=qnx`, then attach `build/dist/*qnx*`
to the v0.6.0 release.

## 3. The video (Dhairya and Harsh, 1 to 2 hours)

- The QNX run writes the storyboard with its own numbers:
  `results/qnx-<date>/VIDEO_SCRIPT.md`. Copy it over docs/VIDEO_SCRIPT.md
  and commit it with the results (`scripts/qnx_run.sh results
  results/qnx-<date>` writes it again). It says on the spot if the run does
  not show what a scene claims (a missed deadline, no sporadic budget), so
  nothing false gets said on camera.
- Follow docs/VIDEO_SCRIPT.md (2:56, fifteen scenes: a real moment from the
  drive, what it is and the problem, proof it runs on QNX and how to read the
  dashboard, why QNX in three steps, failure handled, try it), recorded from
  `./twinlane qnx`. docs/EXPLAIN.md is the plain-words guide to every part.
  The diagram frames for scenes 2, 3 and 15 are ready in `video/frames/`; the
  kernel-trace scene uses the files from step 2. The YouTube thumbnail is
  `docs/brand/twinlane-youtube.png`.
- Under three minutes, public on YouTube, no copyrighted music.
- Paste the link into docs/DEVPOST.md ("Links") and the README.

## 4. GitHub Pages (Dhairya, repo owner, 2 minutes)

Settings → Pages → Source: GitHub Actions. The replay of a recorded run then
has a public link; put it in docs/DEVPOST.md.

## 5. The Devpost form (Harsh, 30 minutes)

| Field | From |
|---|---|
| Category | Automotive & Mobility |
| Tagline, Inspiration, What it does, How we built it, Challenges, Accomplishments, What we learned, What's next, Built with | the sections of docs/DEVPOST.md, in that order |
| Build and run instructions, Evidence of QNX use | the same sections of docs/DEVPOST.md |
| Repository | https://github.com/DhairyaPatel-Devloper/score-aip-qnx |
| Video | the YouTube link from step 3 |
| Codelab (Best Codelab prize) | https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/CODELAB.md, and mention that it is also submitted to QNX's official codelabs: https://github.com/qnx/codelabs/pull/146 |
| Team | both members added on Devpost |

## 6. Upstream (Harsh, 5 minutes)

- Done on 14 Dec: Harsh signed the Eclipse Contributor Agreement for the
  email address on the commits, which Eclipse needs before it can merge
  https://github.com/eclipse-score/ai_platform/pull/34.
- Watch that pull request and https://github.com/qnx/codelabs/pull/146 for
  review comments, and answer them.

## Before pressing Submit

- [ ] README renders on GitHub and its links work; the CI badge is green
- [ ] `results/qnx-*` is on `main` (the evidence that it runs on QNX)
- [ ] The video is public, under three minutes, linked in Devpost
- [ ] Devpost has the repository, video and codelab links and every field filled
