# Upstream: what we found in Eclipse S-CORE, and what we report back

This project implements parts of Eclipse S-CORE's AI Platform on QNX 8.0.
While building it we read the upstream specs closely. This page lists the
upstream items we build on, the gaps we found while implementing them, and the
text we plan to post upstream.

Nothing on this page has been posted yet. Posting is a decision for the
team (see "Posting plan" at the end).

## Upstream items this project builds on

| Upstream item | State (13 Dec 2026) | How we use it |
|---|---|---|
| [AI Platform feature request](https://eclipse-score.github.io/score/main/features/ai_platform/index.html) | Draft, `experimental_ai_platform` | Scope: QNX priority 1, mock adapter, ONNX Runtime for QM, static backend selection, phases 1 to 4 |
| [AI Platform requirements](https://eclipse-score.github.io/score/main/features/ai_platform/requirements/index.html) | 9 feature requirements, status valid | Traced one by one in `docs/SPEC_MAPPING.md` |
| [eclipse-score/ai_platform#2](https://github.com/eclipse-score/ai_platform/issues/2) "AI Model Package - manifest and minimal lifecycle API" | Open, no comments | We implement its manifest and its four lifecycle calls on QNX |
| [eclipse-score/ai_platform#19](https://github.com/eclipse-score/ai_platform/pull/19) "feat(model_package): specify manifest and minimal lifecycle API" | Open PR (11 Nov 2026), docs + JSON Schema + Python tests | We vendor its `manifest.schema.json` and validate every package we ship against it in CI |
| [eclipse-score/ai_platform](https://github.com/eclipse-score/ai_platform) repository | Template code only (`component_example`) | Confirms there is no implementation yet |
| Open issues on the feature request page: "ONNX support on QNX", "Choice of QNX inference engine", "Resource arbitration and freedom from interference" | Open | R2, R6, R7 in `docs/PRD.md` give a working data point for each |

## Findings from implementing the AI Model Package draft (PR #19)

We wrote a C implementation of the draft's manifest checks and lifecycle on a
constrained target. These are the places where the draft left us guessing.
Severity is our own estimate.

### F1. The BOM is not covered by any digest (high)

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

### F2. No signature algorithm or key identifier (medium)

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

### F3. `runtime` can only express a lower bound (medium)

The pattern allows `id>=X.Y.Z` only. A package cannot exclude a known-bad
runtime release or a future major version with a breaking operator set, so
`RUNTIME_INCOMPATIBLE` can never fire for "too new".

Suggestion: allow a range (`>=1.17.0,<2.0.0`) or a caret form.

Our implementation: accepts the draft form; our runtimes report SemVer
versions (`aip-native-mlp 1.0.0`, `aip-native-llm 1.0.0`).

### F4. `Load()` version constraint grammar is undefined (medium)

The lifecycle text defines `Load(ModelId id, VersionConstraint constraint)` and
the error `VERSION_UNSATISFIED`, but not the constraint syntax.

Suggestion: reuse the runtime constraint grammar, plus `*`.

Our implementation: `*`, `=X.Y.Z`, `>=X.Y.Z`, `^X.Y.Z` (same major).

### F5. Last-known-good approval has no defined record (medium)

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

### F6. No way to remove versions (medium, constrained ECUs)

There is register, but no deregister or garbage collection. On a small target,
staged and inactive versions accumulate until `STORAGE_ERROR`.

Suggestion: add `remove(name, version)` that refuses the active version and the
rollback target.

Our implementation: not yet; listed in `docs/ROADMAP.md`.

### F7. Path rule relies on regex lookahead (low)

The `files[].path` pattern uses `(?!...)` lookaheads. ECMA-262 has them, but
several validators used on embedded targets (RE2-based, POSIX ERE) do not, so the
schema cannot be applied as-is there. The prose rules (no absolute paths, no
`.` or `..` segments) are clear, so implementations end up re-coding them.

Our implementation: checks the path rules in code (`core/aip_pkg.c`).

### F8. "Verification binds the runtime": the record format is open (low)

The draft says a verification record binds content, runtime and trust policy, and
any change invalidates it. It does not say what the record holds, so two
implementations cannot share a store.

Our implementation: the record stores the aggregate hash, the key id, and the
runtime id and version that were checked. Load re-checks the runtime version
and refuses with `NOT_VERIFIED` if it changed.

### F9. Register does not say what happens when the stored copy is bad (high)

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

### Answers to the draft's open questions, from our build

| Open question | What we did on QNX |
|---|---|
| OCI or plain tar for constrained ECUs? | A plain directory (or tar of it) holding `manifest.json`, `signatures/`, `model/`, `bom/`. It was enough. Our C verifier stays small and needs no OCI parser |
| One OEM key or multi-signature? | Several trusted keys; any one valid signature passes. Multi-signature needs F2 first |
| Rollback on load failure only, or on health report too? | Explicit `rollback()` only; health policy calls `approve()` for last-known-good. Automatic triggers are left to the OEM |

## Draft comment for ai_platform PR #19

> Hi, we are building an implementation of this draft on QNX OS 8.0 for the
> QNX Global Hackathon (C, resource manager, Ed25519 via Monocypher, plain
> directory packages). Our packages validate against `manifest.schema.json`
> from this PR. While implementing it, we hit a few gaps. Sharing them in case
> they help the partner review:
>
> 1. The BOM is referenced by path only and is not in `files`, so its content
>    is not covered by the aggregate hash or the signature. Could `bom` carry a
>    hash, or should the BOM be required in `files`?
> 2. There is no signature scheme or key id in the signed data. That makes key
>    rotation and the multi-signature question hard to express.
> 3. `runtime` allows only a lower bound.
> 4. The `Load()` constraint grammar is not defined.
> 5. Last-known-good approval has no defined record, so rollback eligibility is
>    implementation-defined.
> 6. No remove/GC call for staged or inactive versions on small targets.
> 7. The path pattern needs regex lookahead, which some embedded validators lack.
> 8. Register: if the first upload of a name and version is tampered or
>    unverifiable, the genuine package becomes an identity conflict or a no-op
>    that keeps the bad bytes. Binding identity only to a copy that would pass
>    Verify fixes both and gives a repair path.
>
> Details and our choices: <link to docs/UPSTREAM.md>. Happy to turn any of
> these into separate issues or a PR against the draft if that is useful.

## Posting plan

1. Team agrees on the text above.
2. Harsh or Dhairya posts it on PR #19 from their own GitHub account.
3. Link the comment URL here and in the Devpost "Evidence of QNX use" section.
