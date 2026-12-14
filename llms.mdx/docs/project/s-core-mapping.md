# S-CORE mapping (/docs/project/s-core-mapping)

How score-aip covers the Eclipse S-CORE AI Platform feature requirements and
the AI Model Package draft, where the code is, and what proves it. Requirement
wording below is our paraphrase; the source is the
[AI Platform requirements page](https://eclipse-score.github.io/score/main/features/ai_platform/requirements/index.html)
and [ai_platform PR #19](https://github.com/eclipse-score/ai_platform/pull/19).

## Feature requirements [#feature-requirements]

| S-CORE requirement | What score-aip does | Code | Proof |
|---|---|---|---|
| `feat_req__ai_platform__workloads_execution` (run ML inference workloads) | Two real models: a perception MLP and a tiny Llama planner, executed by native runtimes on verified bytes | `backends/backend_mlp.c`, `backends/backend_llm.c`, `core/aip_core.c` | `test_backends` (C output equals PyTorch on 40 golden prompts), `demo_drive` |
| `feat_req__ai_platform__safety_backends` (safety-relevant workloads on suitable backends) | Safety domain: no queue, served inline at the client's priority with a hard deadline; small deterministic runtimes with no allocation per request; priority-inheritance locks; the service survives its own crash (supervisor, client reconnect, fail-fast `SCOREAI_EUNAVAIL` for the fail-safe) | `core/aip_core.c` (`aip_core_submit`), `os/qnx/aip_server_qnx.c`, `core/aip_supervise.c`, `client/scoreai.c` | `demo_priority`, `demo_mixed`, `demo_drive` (0 misses, crash test), `demo_restart` |
| `feat_req__ai_platform__embedded_efficiency` (fit embedded targets) | 16,964- and 449,760-parameter models; no heap allocation on the invoke path of the native runtimes; models stay resident and are hashed once | `backends/`, `core/aip_core.c` (residency) | RESULTS.md latency and footprint |
| `feat_req__ai_platform__qnx_linux_support` (QNX and Linux) | One core and API; QNX resource manager and Linux socket transports | `os/qnx/`, `os/linux/` | `make test` (Linux), `scripts/qnx_run.sh test` (QNX), `make qnx-check` |
| `feat_req__ai_platform__model_verification` (verify models before use) | Ed25519 over the manifest, SHA-256 per file and aggregate, BOM covered, trust store, verified record required to activate and re-checked on activate | `core/aip_pkg.c` (`aip_pkg_verify`, `aip_pkg_activate`) | `test_pkg` (129 checks), `demo_lifecycle`, three hostile packages in `demo_drive` |
| `feat_req__ai_platform__static_backend` (backend fixed at build/integration time) | Runtimes compiled in by `make BACKENDS=...`; a package names its runtime and verify refuses an incompatible one; no runtime switching | `Makefile`, `backends/aip_backends.c` | `test_pkg` (`RUNTIME_INCOMPATIBLE`) |
| `feat_req__ai_platform__agent_execution` (run agent / LLM workloads) | The LLM planner runs in the QM domain beside the safety model: deferred replies, `SCHED_SPORADIC` budget on QNX, deadlines with partial output | `core/aip_core.c` (QM queue), `os/qnx/aip_platform_qnx.c` | `demo_mixed`, `demo_drive`, `demo_budget` (the LLM's CPU share with and without priority-5 hogs on every CPU), `demo_async` (LLM answers by pulse on a single-threaded client), `pidin` snapshots in `results/qnx-*` |
| `feat_req__ai_platform__model_lifecycle` (deploy, update, roll back models) | The PR #19 lifecycle (below) plus approve (last-known-good), remove (finding F6) and shadow (finding F12: a verified version compared on the active version's live requests, with `shadow_frames=N` before activation) | `core/aip_pkg.c`, `core/aip_core.c` (shadow) | `test_pkg`, `test_core`, `demo_lifecycle`, `demo_drive` upgrade, rollback and `-S` shadow |
| `feat_req__ai_platform__observability` (expose runtime behaviour) | Per-model invokes, timeouts, partials, p50/p99/max, memory, CPU time (per-thread CPU clock); status totals; `/dev/score/status`; slogger2; tracelogger events; JSON traces | `core/aip_metrics.c`, `core/aip_core.c` (`run_job`), `tools/scoreai_cli.c` (`top`, `models`), `os/qnx/aip_server_qnx.c` (`render_status`), `os/qnx/aip_platform_qnx.c` | `scoreai top`, `cat /dev/score/status`, `tests/test_core.c` (CPU clock checks), `results/*/drive_trace.jsonl` |

The feature request also asks for a mock adapter for testing without
hardware (`aip-stub`, kept from v0.1) and names ONNX Runtime for QM models.
Since 0.6.9 score-aip runs ONNX models through ONNX Runtime in the QM domain
(`backends/backend_onnx.c`): any ONNX Runtime from 1.14 on, opened at
start-up, one thread on the QM worker, refused in the safety domain.
`make test` uses a stand-in library with the same C API; ONNX Runtime
1.29.1 itself passed `tests/ort_real.sh` in CI (0.6.15).

## AI Model Package draft (PR #19) [#ai-model-package-draft-pr-19]

| Draft item | score-aip | Code |
|---|---|---|
| Manifest: `name`, `version`, `hash`, `files`, `runtime`, `interface`, `safety`, `signature`, `rollback.min_version`, `bom` | Parsed and checked; paths sorted, unique, relative, no `..` | `aip_pkg.c`: manifest parser |
| Aggregate hash: SHA-256 over `"<path>\0<hash>\n"` records | Recomputed on verify | `aip_pkg_verify()` |
| `Register` | Staged copy, published by `rename()`; idempotent for identical bytes | `aip_pkg_register()` |
| `Verify` | Signature, file hashes, aggregate, runtime; writes a verified record | `aip_pkg_verify()` |
| `Activate` | Requires the record, re-verifies, atomic `ACTIVE` + `HISTORY` | `aip_pkg_activate()` |
| `Rollback` | Newest approved, verified predecessor; signed floor enforced | `aip_pkg_rollback()` |
| Remove (not in the draft; our finding F6) | Refuses the active version and the rollback target; a removed version keeps its hash, so it can only return with the same bytes | `aip_pkg_remove()` |
| `Load` resolves to the active verified version | Name + constraint (`*`, `=`, `>=`, `^`) | `aip_pkg_resolve()` |
| Error codes `INVALID_PACKAGE` ... `INVALID_ARGUMENT` | Same set, same names (`scoreai_pkg_strerror()`) | `include/scoreai.h` |
| Schema | Vendored; every shipped manifest validates | `tests/test_manifest_schema.py` |

Where the draft left gaps we made a choice and documented it in
[UPSTREAM.md](/docs/project/upstream): the BOM must be a listed file (F1), Ed25519 with a
key id derived from the public key (F2), a defined constraint grammar for
Load (F4), an explicit approve step for last-known-good (F5).

## Product requirements (PRD) status [#product-requirements-prd-status]

| PRD | Requirement | Status |
|---|---|---|
| R1 | Real models (classifier, small language model) | Done |
| R2 | Optional ONNX Runtime backend for QM | Done in 0.6.9 (`backends/backend_onnx.c`); checked against ONNX Runtime 1.29.1 in 0.6.15 (`tests/ort_real.sh`) |
| R3 | Mock adapter | Done (`aip-stub`) |
| R4 | Backends chosen at build time | Done |
| R5 | Deadlines with clean cancellation, partial answers, queued-job cancel | Done |
| R6 | Budgets per criticality domain | Done (`SCHED_SPORADIC` on QNX) |
| R7 | Concurrent clients without head-of-line blocking | Done (attribute lock released, per-session state) |
| R8 | Package identity, staging, verification, activation, rollback | Done |
| R9 | Signed model verification before load | Done |
| R10 | Load resolves only the active verified version | Done |
| R11 | Per-operation access control | Done with libsecpol; example policy untested on a policy image |
| R12 | Secure handoff for large inputs | Done (QNX handles, Linux sealed memfd); QNX limit in SECURITY.md |
| R13 | Reclaim disconnected clients | Done (`close_ocb`, SIGKILL test in `demo_stress`) |
| R14 | Metrics | Done |
| R15 | Portable core, same API on Linux | Done |
| R16 | Efficient embedded runtime | Done for the native runtimes |
| R17 | CPU cost per request and per model | Done (per-thread CPU clocks) |
| R18 | Priority each request ran at | Done (`sched_curpriority`, `PRIO`/`FROM`) |
| R19 | QM budget under contention | Done (`demo_budget`); QNX numbers from the team's run |
| R20 | Survive a crash of the service | Done (supervisor, reconnect with session replay; 6 ms on Linux) |
| R21 | No priority inversion inside the service | Done (`PTHREAD_PRIO_INHERIT`) |
| R22 | Event-driven clients | Done on QNX (`scoreai_invoke_async()`, secure pulses); `SCOREAI_ENOSYS` on Linux |
| R23 | LLM off the safety path's CPUs | Done (`-Q cpu=N` runmask) |
| R24 | Only trusted clients open safety-domain models | Done (QNX custom ability `scoreai/safety` + `ConnectClientInfoAble()`; Linux group) |
| R25 | Least privilege for the service itself | Done on QNX (30 abilities denied and locked after start-up); untested on a policy image |
| R26 | Know what a crashed service was doing | Done (black box in shared memory, post-mortem, `scoreai blackbox`) |
| R27 | Releases that cannot be mixed up | Done (one version source, HELLO handshake, SemVer release workflow) |

## Out of scope [#out-of-scope]

- Dynamic backend selection: S-CORE rejected it; score-aip does not do it.
- Training, data pipelines and model optimisation.
- Safety certification. score-aip shows mechanisms; it is not a certified
  product, and its models are demonstrators.

---

*From [docs/SPEC_MAPPING.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/SPEC_MAPPING.md) in the repository.*