# Stub QNX OS 8.0 sysroot for compile checks

`make qnx-check` compiles the QNX-only sources (`os/qnx/*.c`) on Linux with
`-nostdinc` against these headers. They hold only the types, constants and
prototypes those files use, written from the synopses in the QNX SDP 8.0
documentation (C Library Reference, System Security Guide). Nothing is copied
from the SDP.

This catches typos, wrong argument counts, missing includes and accidental
glibc-only calls. It cannot catch a difference between these stubs and the
real SDP headers: the real proof is `make qnx` with `qcc` (docs/RUNBOOK_QNX.md).

Each definition must sit in the header where the real SDP has it, or the
check hides a missing include. In Dec 2026 a real QNX build failed because
`os/qnx/aip_server_qnx.c` used `_NTO_TRACE_USERFIRST` without
`<sys/trace.h>`: the stub had put it in `<sys/neutrino.h>`. It now lives in
`sys/trace.h`, as in the SDP and in the synopsis of `trace_logi()`.
