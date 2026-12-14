# Roadmap (/docs/project/roadmap)

What comes after the hackathon, in rough order of value.

## Near term [#near-term]

- **QNX hardware run.** Repeat `scripts/qnx_run.sh test` on a Raspberry Pi 5
  or an automotive SoC board (`make TARGET=qnx ARCH=aarch64le`) to replace
  emulated timings with real ones.
- **Policy-enabled image.** Merge `policy/scoreai.policy` into an image built
  with `mkqnximage --secpol=secure`, start score-aip and clients with their
  types, and add the run to `results/`.
- **Safety lane on a policy image.** Grant `scoreai/safety` to the
  safety clients' type in the policy (already in `policy/scoreai.policy`)
  and show `demo_safety_gate` there, with procnto `-bl`.
- **ONNX Runtime on QNX.** The adapter (`backends/backend_onnx.c`, 0.6.9)
  runs with any ONNX Runtime from 1.14 on, and QNX lists ONNX Runtime among
  its ported inference runtimes (a fork in qnx-ports). Build it for QNX 8.0,
  put `libonnxruntime.so` on the target, and run `perception-onnx` there next
  to the built-in network, with timings in `results/`.
- **No new code after start-up, by default.** `-X` (0.6.11) does it on
  request; once the QNX run's `nocode.txt` shows it serving, make it the
  default.
- **Black box to persistent storage.** The next instance already writes a
  crashed one's post-mortem to `SCOREAI_POSTMORTEM_DIR`; a target image
  should point it at persistent storage, and the default could be the store.
- **CPU budgets per request.** The per-thread CPU clock that now measures
  every request could also stop one that has used more CPU than its model
  is allowed, separately from its wall-clock deadline.
- **Boot image integration.** `mkqnximage` snippets
  (`local/snippets/*.custom`) that put score-aip, its store, its trust keys
  and its policy into a target image and start it at boot.

## Medium term [#medium-term]

- **Upstream.** Findings F1 to F9 are posted on the S-CORE package draft
  and fixes for F1, F7 and F9 are open (`docs/UPSTREAM.md`). Post F10, F11
  and F12, then align score-aip with what is merged. S-CORE uses C++ and Rust with Bazel; a port of the core to one of
  them, starting with the manifest and package parsers (Rust), would make
  upstreaming realistic.
- **Health policy hook.** Let an integrator's health monitor call `approve`
  and `rollback` (for example from the QNX process launch and monitor
  service) instead of the scripted health check in the demo.
- **Key rotation and revocation.** A signed trust-store update and a key id
  in the signed manifest data (finding F2).

## Done since this list was first written [#done-since-this-list-was-first-written]

- **Shadow mode** (0.6.18), our upstream finding F12: a verified version
  runs on copies of the active version's requests and is compared with it;
  `shadow_frames=N` holds back its activation until N frames are compared.

- **No new code after start-up** (0.6.11, `-X`): QNX denies and locks
  `prot_exec` and `prot_write_and_exec`; Linux uses a seccomp filter, which
  CI tests.
- **Removing versions** (0.6.10), our upstream finding F6:
  `scoreai pkg remove` refuses the active version and the rollback target,
  and a removed version can only come back with the same bytes.
- **ONNX Runtime for QM models** (0.6.9): `backends/backend_onnx.c`, opened
  with `dlopen()` before the lockdown, one thread on the QM worker,
  `RunOptionsSetTerminate()` for cancel and deadlines, refused in the safety
  domain. Checked against the real ONNX Runtime 1.29.1 in 0.6.15
  (`tests/ort_real.sh`, `results/onnxruntime-20261214/`).
- **Knowing the moment the service dies** (0.5.0): a channel with
  `_NTO_CHF_COID_DISCONNECT` gets `_PULSE_CODE_COIDDEATH` when the service's
  channel goes away (`demo/demo_death.c`).
- **Asynchronous QM requests** (0.3.0): `scoreai_invoke_async()` returns at
  once, the service sends a registered pulse when the request ends, and
  `scoreai_collect()` fetches the answer (`demo/demo_async.c`).

## Not planned [#not-planned]

- Dynamic backend selection at run time (S-CORE rejected it).
- Training or model optimisation inside the service.

---

*From [docs/ROADMAP.md](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/ROADMAP.md) in the repository.*