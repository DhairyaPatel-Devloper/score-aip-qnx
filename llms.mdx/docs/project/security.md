# Security (/docs/project/security)

score-aip decides which AI models run on a vehicle computer and who may use
them. This page states what it protects, how, and where it falls short.

## What is protected [#what-is-protected]

| Asset | Threat | Control | Code |
|---|---|---|---|
| Which model runs | A modified, unsigned or wrongly signed model | Ed25519 signature over the exact manifest bytes by a key in the trust store; SHA-256 of every file and the aggregate hash; verified record required to activate, re-checked on activate | `core/aip_pkg.c` |
| Model identity | Different bytes published under a released name and version | `IDENTITY_CONFLICT` at register | `aip_pkg_register()` |
| Supply-chain record | Swapping the AI bill of materials after signing | The BOM must be a listed, hashed file | `aip_pkg_verify()` |
| The store | Path traversal or absolute paths in a manifest | Relative, sorted, unique paths only; no `..` | `aip_pkg_path_ok()` |
| Downgrades | Rolling back to a known-vulnerable version | Signed `rollback.min_version` floor (`ROLLBACK_FORBIDDEN`) | `aip_pkg_rollback()` |
| Bad updates | A verified but misbehaving version | Approved last-known-good and rollback | `aip_pkg_approve()`, `aip_pkg_rollback()` |
| Bad updates, before they act | A verified version that answers wrongly on this car's inputs | Shadow mode: the candidate runs on copies of the active version's requests and is compared; its answers never reach a client; only a verified version can shadow; `shadow_frames=N` refuses its activation until N frames are compared; at most 4 shadows with 32 queued frames of 8 KiB each, a full queue drops copies instead of slowing requests; `lifecycle` permission | `core/aip_core.c` (`shadow_start`, `shadow_feed_locked`, `shadow_gate`), `tests/test_core.c`, `tests/e2e_linux.sh` |
| Who may do what | An app installing models or loading unsigned ones | Per-operation permissions `load`, `invoke`, `lifecycle`, `admin` against the kernel's `_msg_info` (QNX secpol) or `SO_PEERCRED` (Linux) | `os/qnx/aip_access_qnx.c`, `os/linux/aip_server_linux.c` |
| The safety path | A QM app opening the safety model to take its sessions or hold its runtime | QNX: custom ability `scoreai/safety`, checked per safety load with `ConnectClientInfoAble()` against the kernel's record of the sender (fails closed). Linux: `SECPOL_scoreai_safety_GID` | `safety_allowed()` in both servers |
| Code in the service, if it is compromised | Loading a library, making memory executable, running another program | With `-X`, after start-up: QNX denies and locks `prot_exec` and `prot_write_and_exec` (spawn and fork already locked); Linux installs a seccomp filter on every thread that refuses executable mappings and `execve`. The service exits rather than serve without it | `os/qnx/aip_nocode_qnx.c`, `os/linux/aip_nocode_linux.c` |
| The system, if the service is compromised | A hijacked service spawning processes, mapping physical memory, touching I/O or interrupts, adding paths, changing identity | QNX: 30 abilities denied and locked for root and non-root right after start-up | `lockdown()` in `os/qnx/aip_server_qnx.c` |
| Other clients' sessions | Using or cancelling another client's session | Sessions belong to a connection; operations on foreign sessions are refused | `core/aip_core.c` |
| Availability | Malformed or hostile messages, clients that die mid-request, LLM load starving safety work | Strict size checks on every request; `close_ocb` cleanup; safety requests never queue behind QM work; QM CPU budget (QNX) | `os/qnx/aip_server_qnx.c`, `core/aip_core.c` |
| Large inputs | The service writing into, or reading past, a client's buffer | QNX: single-use, read-only handle bound to the service PID; size checked against the object. Linux: memfd sealed against writes and resizing | `map_handle()`, `os/linux/aip_server_linux.c` |
| What a model is asked | Inputs outside what it was trained on: out of range, unlike the training data, NaN or infinite | A signed operating-domain monitor checks a private copy of every request before the model runs, and the model runs on that copy, so what was checked is what is used; the answer is flagged, or refused with `SCOREAI_F_IN_DOMAIN` or `monitor=enforce` | `core/aip_monitor.c`, `run_job()` in `core/aip_core.c` |
| The monitor itself | A malformed monitor file | Parsed only after the package's signature and every hash have been verified, and checked against the model's inputs (`INVALID_PACKAGE`) | step 5 of `verify_locked()` in `core/aip_pkg.c` |
| Which code runs ONNX models | A package or a client choosing the library, or a library other than the one the integrator named | ONNX Runtime is opened once, at start-up, from `SCOREAI_ORT_LIB` (the service's environment, set by the integrator) or the loader path. Nothing in a package or a request names a library; a library named in the variable that fails is not replaced by another | `ort_init()` in `backends/backend_onnx.c` |
| What ONNX Runtime runs | Model bytes changed between verification and load; files pulled in through external-data references | The verified bytes are handed over (`CreateSessionFromArray`), never a path | `onnx_model_load()` |
| The safety lane, from QM runtimes | A runtime that allocates inside a run (ONNX Runtime) serving safety requests | `qm_only`: activation and load refuse it when the deployment config puts the package in the safety domain | `aip_core_pkg()`, the load path in `core/aip_core.c` |
| Availability, when the service itself fails | A request that crashes the service, retried in a loop; a service that hangs, or hangs while starting | The `-W` supervisor restarts a crash at once, slows a crash storm (from the fifth restart in 10 s, 500 ms each), kills a service that stops beating or never comes up | `core/aip_supervise.c` |

Verification of all of this: `tests/test_pkg.c` (156 checks, including every
hostile package in `models/packages/bad/`), `demo_lifecycle`, `demo_secpol`,
`demo_safety_gate`, `demo_fuzz` (malformed messages on both transports, and
hostile inputs to perception through a real session and its domain
monitor: 224,348 messages and 100,000 inputs under ASan + UBSan with no
finding, `results/linux-20261213/fuzz-0.6.7.txt`), the monitor parser
against 3,000 mutated files (`tests/test_core.c`), `demo_stress` (SIGKILLed
clients), the supervisor tests in `tests/e2e_linux.sh`, the ONNX Runtime
rules in `tests/e2e_onnx.sh` and `tests/test_backends.c` (against the
stand-in library `tests/fake_ort.c`) and in `tests/ort_real.sh` (against
ONNX Runtime 1.29.1), and the ASan, UBSan and TSan runs in CI.

## Known gaps [#known-gaps]

- **QNX shared-memory inputs can change during a read.** The handle is
  read-only for the service, but the client keeps its own mapping and can
  modify the buffer while the service reads it. This can only spoil that
  client's own result: no runtime trusts sizes or offsets found inside input
  data. For a model with a domain monitor the gap is closed: the service
  copies the input before checking it and the model runs on the copy. The
  Linux build seals the buffer completely.
- **ONNX Runtime runs inside the service.** It is a large third-party
  runtime in the service's own address space. The adapter feeds it only
  verified models, only in the QM domain, on one thread under the QM
  budget, but does not isolate it: a defect in it can crash the service
  (the supervisor restarts it at once and the black box keeps the
  evidence). Moving QM runtimes into a separate process is the stronger
  design.
- **No key rotation or revocation.** The trust store is a directory of public
  keys. Removing a key stops new verifications but does not touch packages
  already verified.
- **Developer mode** (`score-aip -D`) loads unsigned models for anyone with
  the `admin` permission. Never enable it on a production image.
- **The example policy** in `policy/scoreai.policy` has not been tested on a
  policy-enabled image. Without a policy, libsecpol falls back to the
  service's `SECPOL_scoreai_<perm>_GID` variables, else root only.
- **The black box is readable by the service's user.** It holds model
  names, client pids and timings, not inputs or outputs, in a mode-0600
  shared-memory object. Anyone running as that user (or root) can read it.
- **The lockdown is not tested on a policy-enabled image.** If
  `procmgr_ability()` refuses the list, the service logs it and keeps its
  start-up abilities; status shows 0 locked.
- **No confidentiality.** Models and inputs are not encrypted at rest or in
  transit between processes.
- **The demonstration signing key** (`models/trust/dev.pub`) belongs to this
  repository. Its private half is not in the repository; real deployments use
  their own keys.

## Reporting [#reporting]

Please report security problems privately to the maintainers through
GitHub's private vulnerability reporting on this repository, not in a public
issue.

---

*From [SECURITY.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/SECURITY.md) in the repository.*