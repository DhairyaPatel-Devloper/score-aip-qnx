# Security

score-aip decides which AI models run on a vehicle computer and who may use
them. This page states what it protects, how, and where it falls short.

## What is protected

| Asset | Threat | Control | Code |
|---|---|---|---|
| Which model runs | A modified, unsigned or wrongly signed model | Ed25519 signature over the exact manifest bytes by a key in the trust store; SHA-256 of every file and the aggregate hash; verified record required to activate, re-checked on activate | `core/aip_pkg.c` |
| Model identity | Different bytes published under a released name and version | `IDENTITY_CONFLICT` at register | `aip_pkg_register()` |
| Supply-chain record | Swapping the AI bill of materials after signing | The BOM must be a listed, hashed file | `aip_pkg_verify()` |
| The store | Path traversal or absolute paths in a manifest | Relative, sorted, unique paths only; no `..` | `aip_pkg_path_ok()` |
| Downgrades | Rolling back to a known-vulnerable version | Signed `rollback.min_version` floor (`ROLLBACK_FORBIDDEN`) | `aip_pkg_rollback()` |
| Bad updates | A verified but misbehaving version | Approved last-known-good and rollback | `aip_pkg_approve()`, `aip_pkg_rollback()` |
| Who may do what | An app installing models or loading unsigned ones | Per-operation permissions `load`, `invoke`, `lifecycle`, `admin` against the kernel's `_msg_info` (QNX secpol) or `SO_PEERCRED` (Linux) | `os/qnx/aip_access_qnx.c`, `os/linux/aip_server_linux.c` |
| Other clients' sessions | Using or cancelling another client's session | Sessions belong to a connection; operations on foreign sessions are refused | `core/aip_core.c` |
| Availability | Malformed or hostile messages, clients that die mid-request, LLM load starving safety work | Strict size checks on every request; `close_ocb` cleanup; safety requests never queue behind QM work; QM CPU budget (QNX) | `os/qnx/aip_server_qnx.c`, `core/aip_core.c` |
| Large inputs | The service writing into, or reading past, a client's buffer | QNX: single-use, read-only handle bound to the service PID; size checked against the object. Linux: memfd sealed against writes and resizing | `map_handle()`, `os/linux/aip_server_linux.c` |

Verification of all of this: `tests/test_pkg.c` (129 checks, including every
hostile package in `models/packages/bad/`), `demo_lifecycle`, `demo_secpol`,
`demo_fuzz` (thousands of malformed messages on both transports),
`demo_stress` (SIGKILLed clients), and the ASan, UBSan and TSan runs in CI.

## Known gaps

- **QNX shared-memory inputs can change during a read.** The handle is
  read-only for the service, but the client keeps its own mapping and can
  modify the buffer while the service reads it. This can only spoil that
  client's own result: no runtime trusts sizes or offsets found inside input
  data. The Linux build seals the buffer completely.
- **No key rotation or revocation.** The trust store is a directory of public
  keys. Removing a key stops new verifications but does not touch packages
  already verified.
- **Developer mode** (`score-aip -D`) loads unsigned models for anyone with
  the `admin` permission. Never enable it on a production image.
- **The example policy** in `policy/scoreai.policy` has not been tested on a
  policy-enabled image. Without a policy, libsecpol falls back to the
  service's `SECPOL_scoreai_<perm>_GID` variables, else root only.
- **No confidentiality.** Models and inputs are not encrypted at rest or in
  transit between processes.
- **The demonstration signing key** (`models/trust/dev.pub`) belongs to this
  repository. Its private half is not in the repository; real deployments use
  their own keys.

## Reporting

Please report security problems privately to the maintainers through
GitHub's private vulnerability reporting on this repository, not in a public
issue.
