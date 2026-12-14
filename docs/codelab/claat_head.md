id: safety-ai-and-llm-on-one-qnx-computer
title: A Safety AI and an LLM on One QNX Computer
summary: Sign a perception model, serve it from a QNX resource manager next to an LLM, stop late requests at kernel-enforced deadlines, lock the service down with secpol and abilities, crash and freeze it and read its black box, then ship a model that says what it was trained on.
categories: AI & ML, Security
tags: intermediate
platforms: QEMU, Ubuntu
published: 2026-12-13
featured: false
status: published
authors: Harsh Bhanushali, Dhairya Patel
feedback_link: https://github.com/qnx/codelabs/issues

# A Safety AI and an LLM on One QNX Computer

## Overview
Duration: 3:00

![The live drive dashboard: the 64-beam scan the perception model sees, the brake decision, latency against the 10 ms deadline and the planner's advice](dashboard.jpg)

In a car, the model that decides whether to brake and the language model that
talks to the driver run on the same computer. The first must answer in a few
milliseconds, every time, and only a signed, approved version may run. The
second can be slow, but must never take the CPU away from the first.

In this codelab you package your own perception model, sign it, install it on
score-aip, call it from C with a hard deadline, watch a deadline cut an LLM
short, try to sneak in a modified model, ship an update and roll it back, and
lock the service down with QNX security policy permissions.

### What you'll learn

- how a model becomes a signed, versioned package (the Eclipse S-CORE draft
  format) and why the service refuses anything else;
- how a deadline travels from your call to the kernel to the service on QNX;
- how a safety model and an LLM get different scheduling on one service;
- how per-operation permissions keep apps away from model installation;
- how the service survives its own crash without your app noticing more
  than a few milliseconds, and how its black box tells you why it died;
- how QNX abilities keep an infotainment app away from the safety model;
- how a package says what its model was trained on, and how the service
  flags, or refuses, an input outside it.

### What you'll need

- A Linux x86-64 machine (Ubuntu is fine) with `gcc`, `make` and Python 3 with
  the `cryptography` package (`pip install cryptography`).
- Optional, to run the same steps on QNX 8.0: the QNX SDP 8.0 with a
  [free non-commercial license](https://qnx.github.io/codelabs/get-non-commercial-qnx-license/)
  and QEMU (see
  [Run the Quick Start Target Image on QEMU](https://qnx.github.io/codelabs/setup-qsti-qemu-on-ubuntu/)).

### Where the output comes from

The service is [score-aip](https://github.com/DhairyaPatel-Devloper/score-aip-qnx),
an open-source implementation of the
[Eclipse S-CORE AI Platform](https://eclipse-score.github.io/score/main/features/ai_platform/)
on QNX OS 8.0. The output in each step comes from its Linux development
build, which runs the same code behind the same API, so anyone can follow
along. The project's CI runs every command of this codelab exactly as
written and checks every output shown against a real run; times, pids and
hashes differ from run to run. The **QNX** notes say what is different on
QNX, and the next page shows how to run everything on QNX 8.0 in QEMU.

## Run It on QNX 8.0 (Optional)
Duration: 2:00

Everything in this codelab also runs on a QNX 8.0 target. With the QNX SDP 8.0
installed (a [free non-commercial license](https://qnx.github.io/codelabs/get-non-commercial-qnx-license/)
is enough):

```bash
source ~/qnx800/qnxsdp-env.sh
make qnx                       # builds every program with qcc into build/qnx-x86_64/
scripts/qnx_run.sh all         # boots QNX 8.0 in QEMU, runs every demo, collects the results
scripts/qnx_run.sh live        # the live drive demo, with its dashboard served by the target
```

On the target the service is a resource manager at `/dev/score/aip`, and the
same `scoreai` commands work in the QNX shell. The
[QNX runbook](https://github.com/DhairyaPatel-Devloper/score-aip-qnx/blob/main/docs/RUNBOOK_QNX.md) lists every result file
and what to look for in it.

