# Upstream work (/docs/project/upstream)

This project implements parts of Eclipse S-CORE's AI Platform on QNX 8.0.
While building it we read the upstream specs closely. This page lists the
upstream items we build on, the gaps we found while implementing them, and
what we sent back.

**Status, 13 Dec 2026.** Findings F1 to F9 are posted on ai_platform PR #19
(F10, F11 and F12, from releases 0.5.0, 0.6.4 and 0.6.18, are not posted yet).
Fixes for three of them (F1, F7 and F9) are open as
[ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34). Our
codelab is open in QNX's official codelabs as
[qnx/codelabs#146](https://github.com/qnx/codelabs/pull/146). Both are
described at the end of this page.

## Upstream items this project builds on [#upstream-items-this-project-builds-on]

| Upstream item | State (13 Dec 2026) | How we use it |
|---|---|---|
| [AI Platform feature request](https://eclipse-score.github.io/score/main/features/ai_platform/index.html) | Draft, `experimental_ai_platform` | Scope: QNX priority 1, mock adapter, ONNX Runtime for QM, static backend selection, phases 1 to 4 |
| [AI Platform requirements](https://eclipse-score.github.io/score/main/features/ai_platform/requirements/index.html) | 9 feature requirements, status valid | Traced one by one in `docs/SPEC_MAPPING.md` |
| [eclipse-score/ai_platform#2](https://github.com/eclipse-score/ai_platform/issues/2) "AI Model Package - manifest and minimal lifecycle API" | Open, no comments | We implement its manifest and its four lifecycle calls on QNX |
| [eclipse-score/ai_platform#19](https://github.com/eclipse-score/ai_platform/pull/19) "feat(model_package): specify manifest and minimal lifecycle API" | Open PR (11 Nov 2026), docs + JSON Schema + Python tests | We vendor its `manifest.schema.json` and validate every package we ship against it in CI |
| [eclipse-score/ai_platform](https://github.com/eclipse-score/ai_platform) repository | Template code only (`component_example`) | Confirms there is no implementation yet |
| Open issues on the feature request page: "ONNX support on QNX", "Choice of QNX inference engine", "Resource arbitration and freedom from interference" | Open | R2, R6, R7 in `docs/PRD.md` give a working data point for each. For ONNX on QNX: an ONNX Runtime adapter (`backends/backend_onnx.c`, R2) that runs with any ONNX Runtime from 1.14 on, on the QM worker under its CPU budget, and is refused in the safety domain |

## Findings from implementing the AI Model Package draft (PR #19) [#findings-from-implementing-the-ai-model-package-draft-pr-19]

We wrote a C implementation of the draft's manifest checks and lifecycle on a
constrained target. These are the places where the draft left us guessing.
Severity is our own estimate.

### F1. The BOM is not covered by any digest (high) [#f1-the-bom-is-not-covered-by-any-digest-high]

The manifest references the SPDX AI BOM by path only (`bom: bom/ai-bom.spdx.json`).
`files` lists model files, and the aggregate `hash` covers only `files`. The
signature covers the manifest bytes, so it covers the BOM *path* but not the BOM
*content*. Anyone who can write to the staging area can swap the BOM without
invalidating the signature, and `comp_req__model_package__bom` then holds for
a BOM nobody signed.

Suggestion: either require the BOM to appear in `files`, or turn `bom` into
`{ "path": ..., "hash": "sha256:..." }`.

Our implementation: verify() refuses a package whose BOM is not listed in
`files` (so its digest is checked). Our packages list it.

Proposed fix:
[ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34) lists
the BOM in `files`, leaves the signature as the only object outside them, and
makes verify treat an uncovered BOM as `INVALID_PACKAGE`.

### F2. No signature algorithm or key identifier (medium) [#f2-no-signature-algorithm-or-key-identifier-medium]

`signature` is a path to a detached signature blob. The manifest does not say
which algorithm made it or which key. A verifier with more than one trust
anchor has to try every key, and key rotation or multi-signature (open question 2
in the draft) cannot be expressed in signed data.

Suggestion: add a signed `signature_scheme` (for example `ed25519`) and a
`key_id`, or define the detached signature as a small envelope that carries
them.

Our implementation: Ed25519; `key_id` is the first 8 bytes of SHA-256 of the
public key; verify() tries every key in the trust store and records which one
matched.

### F3. `runtime` can only express a lower bound (medium) [#f3-runtime-can-only-express-a-lower-bound-medium]

The pattern allows `id>=X.Y.Z` only. A package cannot exclude a known-bad
runtime release or a future major version with a breaking operator set, so
`RUNTIME_INCOMPATIBLE` can never fire for "too new".

Suggestion: allow a range (`>=1.17.0,<2.0.0`) or a caret form.

Our implementation: accepts the draft form; our runtimes report SemVer
versions (`aip-native-mlp 1.0.0`, `aip-native-llm 1.0.0`).

### F4. `Load()` version constraint grammar is undefined (medium) [#f4-load-version-constraint-grammar-is-undefined-medium]

The lifecycle text defines `Load(ModelId id, VersionConstraint constraint)` and
the error `VERSION_UNSATISFIED`, but not the constraint syntax.

Suggestion: reuse the runtime constraint grammar, plus `*`.

Our implementation: `*`, `=X.Y.Z`, `>=X.Y.Z`, `^X.Y.Z` (same major).

### F5. Last-known-good approval has no defined record (medium) [#f5-last-known-good-approval-has-no-defined-record-medium]

rollback() picks the most recent predecessor "approved as last known good by
OEM health policy", and the draft says approval "is integration policy, not a
fifth lifecycle call". Without a defined place to record approval, rollback
eligibility is implementation-defined and cannot be tested across
implementations.

Suggestion: define the persisted approval record (who, when, which version)
even if the decision stays with the OEM.

Our implementation: an `approve(name, version)` admin operation, gated by the
`lifecycle` permission, writes a marker next to the version. A health policy
can call it; so can a test.

### F6. No way to remove versions (medium, constrained ECUs) [#f6-no-way-to-remove-versions-medium-constrained-ecus]

There is register, but no deregister or garbage collection. On a small target,
staged and inactive versions accumulate until `STORAGE_ERROR`.

Suggestion: add `remove(name, version)` that refuses the active version and the
rollback target.

Our implementation (0.6.10): `aip_pkg_remove()`, `scoreai pkg remove`. It
refuses the active version and the version a rollback would select now
(`VERSION_IN_USE`, an extension code); a candidate the active version's
signed floor rules out is not a rollback target. Two rules the suggestion
should carry: a removed version that verified keeps its aggregate hash, so
the same name and version can only come back with the same bytes (identity
outlives the files), and the version leaves the store by one `rename()`
before its files are deleted, so a power loss cannot leave half a package.
Tests: `tests/test_pkg.c`, `tests/e2e_linux.sh`, codelab step 16.

### F7. Path rule relies on regex lookahead (low) [#f7-path-rule-relies-on-regex-lookahead-low]

The `files[].path` pattern uses `(?!...)` lookaheads. ECMA-262 has them, but
several validators used on embedded targets (RE2-based, POSIX ERE) do not, so the
schema cannot be applied as-is there. The prose rules (no absolute paths, no
`.` or `..` segments) are clear, so implementations end up re-coding them.

Our implementation: checks the path rules in code (`core/aip_pkg.c`).

Proposed fix:
[ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34) rewrites
the pattern without lookaround and adds a test that compares it with the prose
rule on every path of up to six characters built from `a`, `.`, `_`, `-` and
`/`.

### F8. "Verification binds the runtime": the record format is open (low) [#f8-verification-binds-the-runtime-the-record-format-is-open-low]

The draft says a verification record binds content, runtime and trust policy, and
any change invalidates it. It does not say what the record holds, so two
implementations cannot share a store.

Our implementation: the record stores the aggregate hash, the key id, and the
runtime id and version that were checked. Load re-checks the runtime version
and refuses with `NOT_VERIFIED` if it changed.

### F9. Register does not say what happens when the stored copy is bad (high) [#f9-register-does-not-say-what-happens-when-the-stored-copy-is-bad-high]

`Register` must fail with `IDENTITY_CONFLICT` when the same name and version
arrive with different content, and the draft also says registration does not
authenticate (that is `Verify`'s job). Taken together, the first upload of a
name and version wins, whatever it is. We built exactly that first and found
two failures:

- **Store poisoning.** An upload with a valid manifest and signature but an
  edited model registers (register does not check hashes), fails verify, and
  stays. The genuine package has the same manifest and signature, so it is
  "the same identity, same content" by any manifest-level comparison and is
  accepted as a no-op, while the bad bytes remain. The version can never be
  verified.
- **Squatting.** Junk under `name@version`, signed by nobody trusted, makes
  every later genuine upload an identity conflict.

Suggestion: say that identity binds to an authentic copy. If the stored copy
would pass `Verify`, a different upload is `IDENTITY_CONFLICT`; if it would
not, the new upload replaces it. That also gives a repair path for a copy
damaged in the store: register the genuine package again.

Our implementation: exactly that (`aip_pkg_register()`), with regression tests
for poisoning, squatting and repair in `tests/test_pkg.c`.

Proposed fix:
[ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34) puts
this rule into the register text, the `IDENTITY_CONFLICT` error and the
manifest requirement.

### F10. Activation cannot refuse a model that is too slow for the target (medium, proposal) [#f10-activation-cannot-refuse-a-model-that-is-too-slow-for-the-target-medium-proposal]

Not posted yet. A signed, verified version can still be wrong for the
computer it lands on: a bigger perception network that needs 8 ms per frame
where the integrator budgeted 2 ms passes every check in the draft and then
misses deadlines from its first frame. The draft rightly keeps scheduling
out of the package, so the budget has to come from the integrator's side,
but `Activate()` has no way to say no for this reason.

Suggested text: "An implementation MAY run deployment-defined admission
checks on the version being activated before it becomes active, for
example a timing check against an integrator-defined budget on the target.
If a check fails, activation fails with a dedicated error (for example
`BUDGET_EXCEEDED`), the previously active version stays active, and the
version is not recorded in the activation history, so a rollback cannot
reach it."

Our implementation: `budget_us` in the deployment config; activation runs
the candidate on the target (p99 over up to 300 runs) and refuses it with
`BUDGET_EXCEEDED`, the reply's detail naming what was measured
(docs/ARCHITECTURE.md, "Timing admission"; tests in `tests/test_core.c`
and `tests/e2e_linux.sh`).

### F11. A package cannot say what its model was trained on (medium, proposal) [#f11-a-package-cannot-say-what-its-model-was-trained-on-medium-proposal]

Not posted yet. The draft says who made a model, which version it is and
which runtime it needs, but not the inputs it was trained for. A model
answers just as confidently outside that range: our perception network,
trained on 3 to 35 m/s, says CLEAR at 38.6 m/s for an obstacle that needs
BRAKE. ISO 34503 describes an operational design domain's attributes and
has a clause on monitoring them at run time (docs/SAFETY_CASE.md); the
package is the one place that travels with the model, is signed with it,
and is checked before the model runs.

Suggested text: "A package MAY carry an operating-domain description of
its model's inputs as one more file listed in the manifest (so the
signature covers it), for example per-input bounds and a novelty model
fitted to the training data. An implementation that supports it MUST
validate it at verification against the model's declared inputs, MAY
check each request against it before inference, and MUST make the
verdict available to the caller. Whether an input outside the domain is
answered with a flag or refused is a deployment decision, not the
package's."

Our implementation: `monitor/domain.aipm` (format AIPM v1 in
docs/FORMATS.md: bounds per input element, groups with a "0 means no
reading" flag, and a 65-64-16-64-65 autoencoder whose threshold is the
99.9th percentile of the training data). The service checks a private copy
of each request in 4.7 us before the model runs; every answer carries the
flags, the novelty and a detail ("ego_speed 41.20 m/s above the trained
35.08"); `SCOREAI_F_IN_DOMAIN` per request or `monitor=enforce` per
deployment refuses instead. A package whose monitor does not match its
model's inputs fails verification (`INVALID_PACKAGE`). Measured on 5,000
scans per condition: speeds outside training flagged 100%, wider roads
96.4%, spray 31.5%, 0.1% false alarms; tunnel walls are not caught. Using
it on our own drive found that 42% of frames were below the trained
speeds, which perception 1.1.0 then closed through the normal signed
lifecycle (`tools/train/compare_models.py`). Tests: `tests/test_core.c`,
`tests/test_pkg.c`, `tests/test_aipkg_monitor.py`, `demo/demo_odd.c`,
codelab step 15.

### F12. Nothing between verified and active (medium, proposal) [#f12-nothing-between-verified-and-active-medium-proposal]

Not posted yet. In the draft a version goes from verified straight to
active: the first time it answers for the vehicle is the first time it sees
the vehicle's inputs. A signature proves origin and the hashes prove the
bytes; neither shows the model gives the right answers on this fleet's
inputs, which is the question a release decision needs answered.

Suggested text: "An implementation MAY run a verified version that is not
active on copies of the active version's inputs, without its outputs
reaching any consumer, and compare the two (a shadow run). A deployment MAY
require a minimum shadow run before such a version is activated. A shadow
run MUST NOT delay the active version's requests, and its results MUST be
available to the operator. Rollback MUST NOT require a shadow run."

Our implementation (0.6.18): `scoreai pkg shadow <name> <version>`, the
copy taken after the active version answered and run on a QM worker within
its budget, a class-by-class comparison matrix, the deployment rule
`shadow_frames=N` with the error `SHADOW_PENDING`, and the report over the
existing package reply (protocol unchanged). In our reference drive,
perception 1.1.0 compared 1,850 scans beside 1.0.0 with 0 dropped and 87.6%
agreement. Tests: `tests/test_core.c`, `tests/e2e_linux.sh`, codelab step 17.

### Answers to the draft's open questions, from our build [#answers-to-the-drafts-open-questions-from-our-build]

| Open question | What we did on QNX |
|---|---|
| OCI or plain tar for constrained ECUs? | A plain directory (or tar of it) holding `manifest.json`, `signatures/`, `model/`, `bom/`. It was enough. Our C verifier stays small and needs no OCI parser |
| One OEM key or multi-signature? | Several trusted keys; any one valid signature passes. Multi-signature needs F2 first |
| Rollback on load failure only, or on health report too? | Explicit `rollback()` only; health policy calls `approve()` for last-known-good. Automatic triggers are left to the OEM |

## Posted on ai_platform PR #19 [#posted-on-ai_platform-pr-19]

Posted on 13 Dec 2026 from Harsh's account:
[eclipse-score/ai_platform#19 (comment)](https://github.com/eclipse-score/ai_platform/pull/19#issuecomment-7667372559).
It lists findings F1 to F9 in short form (F10 and F11 came later) and links
back to this page.
Replies go into this section.

## Pull requests we opened [#pull-requests-we-opened]

| Pull request | What it does | State (14 Dec 2026) |
|---|---|---|
| [ai_platform#34](https://github.com/eclipse-score/ai_platform/pull/34) | Fixes F1, F7 and F9 in the PR #19 draft: three signed-off commits on top of #19's branch, with tests (7 pass; 5 before) | Open, waiting for review |
| [qnx/codelabs#146](https://github.com/qnx/codelabs/pull/146) | Adds our codelab to QNX's official codelabs at qnx.github.io/codelabs, in their format, checked with claat and their landing-page tests | Open, waiting for review. An update is ready on the branch locally (generated from docs/CODELAB.md by `tools/codelab_to_claat.py`: the paste race fixed, the crash and freeze, step 15; claat, 0 warnings, 41 tests pass). It uses `scoreai wait` (0.6.3), so it is pushed once main has 0.6.3 |

Eclipse projects also need the Eclipse Contributor Agreement (ECA) on file for
the email address on each commit before they can merge a contribution. Harsh
signed it on 14 Dec 2026.

---

*From [docs/UPSTREAM.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/UPSTREAM.md) in the repository.*