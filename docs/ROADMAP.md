# Roadmap

What comes after the hackathon, in rough order of value.

## Near term

- **QNX hardware run.** Repeat `scripts/qnx_run.sh test` on a Raspberry Pi 5
  or an automotive SoC board (`make TARGET=qnx ARCH=aarch64le`) to replace
  emulated timings with real ones.
- **Policy-enabled image.** Merge `policy/scoreai.policy` into an image built
  with `mkqnximage --secpol=secure`, start score-aip and clients with their
  types, and add the run to `results/`.
- **Remove versions.** `remove(name, version)` that refuses the active
  version and the rollback target, so small targets do not fill up (our
  upstream finding F6).
- **CPU budgets per request.** The per-thread CPU clock that now measures
  every request could also stop one that has used more CPU than its model
  is allowed, separately from its wall-clock deadline.
- **Boot image integration.** `mkqnximage` snippets
  (`local/snippets/*.custom`) that put score-aip, its store, its trust keys
  and its policy into a target image and start it at boot.
- **ONNX Runtime backend for QM models.** The S-CORE feature request names
  ONNX Runtime for non-safety workloads, and the community has ported it to
  QNX 8.0. It fits behind `core/aip_backend.h`; cancellation maps to
  `RunOptionsSetTerminate()`.

## Medium term

- **Upstream.** Propose the nine package-draft findings to the S-CORE AI
  Platform team (`docs/UPSTREAM.md`), then align score-aip with what is
  merged. S-CORE uses C++ and Rust with Bazel; a port of the core to one of
  them, starting with the manifest and package parsers (Rust), would make
  upstreaming realistic.
- **Health policy hook.** Let an integrator's health monitor call `approve`
  and `rollback` (for example from the QNX process launch and monitor
  service) instead of the scripted health check in the demo.
- **Key rotation and revocation.** A signed trust-store update and a key id
  in the signed manifest data (finding F2).
- **Asynchronous QM requests.** Let a client get a pulse
  (`MsgDeliverEvent()`) when a long LLM request completes instead of staying
  reply-blocked.

## Not planned

- Dynamic backend selection at run time (S-CORE rejected it).
- Training or model optimisation inside the service.
