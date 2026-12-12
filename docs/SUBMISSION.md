# Submission draft

Draft for the Devpost form and the video. **Do not submit until every demo
passes in `scripts/qemu_test.sh` on QNX 8.0**; remove any line that describes
something that did not pass.

## Devpost text

### score-aip-qnx: deadline-bound AI inference as a QNX resource manager

Vehicles and robots increasingly run several models on one computer. A slow
planner must never delay a perception model, a late answer must be dropped on
time, and an untrusted process must not be able to use the accelerator or
read another client's data.

Eclipse S-CORE's [AI Platform feature request](https://eclipse-score.github.io/score/main/features/ai_platform/index.html)
(draft, ASIL-B target, QNX as priority 1) asks for a thin, backend-neutral
inference layer. score-aip-qnx implements part of it on QNX 8.0 as a resource
manager at `/dev/score/aip`, using kernel facilities instead of rebuilding
them:

- **Priority inheritance.** A request is served at the caller's priority.
- **Deadlines.** `TimerTimeout()` makes the kernel send an unblock pulse; the
  service cancels the job and answers. It also checks the deadline itself.
- **Zero-copy buffers.** Sealed shared memory and single-use handles. The
  service opens a handle with `shm_open_handle_pid()`, so a client cannot
  make it map a buffer that another process shared with it.
- **Access control.** `secpol_check_permission()` on the kernel-supplied
  message info; root only when no policy is loaded.
- **Cleanup.** A client that crashes releases its models.

Where to look: `src/main.c` (`aip_devctl`, `aip_unblock`, `aip_close_ocb`),
`src/aip_buf.c`, `src/aip_secpol.c`, `client/scoreai.c`.

**Not included:** a real inference engine (the bundled backend simulates
timing), automatic restart, GPU buffers, recording, and any safety
certification.

**Build and run:** QNX SDP 8.0, `qcc`, x86_64 in QEMU. `make`, then
`scripts/qemu_test.sh`.

## Video script (under 3 minutes)

Screen recording of the QNX guest in QEMU; no music, no third-party logos.

| Time | On screen | Narration |
|---|---|---|
| 0:00 | Architecture diagram from the README | "Several AI models, one vehicle computer. The urgent one must not wait." |
| 0:20 | Boot, `score-aip -v &` | "The AI platform is a QNX resource manager, a device file." |
| 0:35 | `demo_deadline` | "Perception finishes in time. The planner is cancelled at its 200 millisecond deadline." |
| 1:05 | `demo_priority` | "A two second job is running. The urgent request still completes at once." |
| 1:30 | `demo_shm` | "Data is shared, not copied. A handle stolen from another process is refused." |
| 2:00 | `demo_secpol` | "Same request, unprivileged user: denied. The kernel says who is asking." |
| 2:20 | `demo_fuzz` | "Malformed requests and dead clients do not take the service down." |
| 2:40 | `src/main.c`, then the repository URL | "All on native QNX mechanisms. Apache 2.0." |

## Before submitting

- [ ] All demos pass on QNX 8.0; numbers quoted above match the recording
- [ ] Repository is public and `LICENSE` is detected by GitHub
- [ ] One category selected (see issue #28)
- [ ] Upstream project URL: https://github.com/eclipse-score/score
- [ ] Teammate Harsh added to the submission
- [ ] Video public on YouTube
- [ ] Change the myQNX password after the hackathon
