# Wire protocol (/docs/reference/protocol)

The same fixed-layout structs travel over both transports. On QNX each request is a `devctl()` on `/dev/score/aip`, a message to the resource manager: the kernel carries the client's priority to the service thread that receives it. On Linux each is one frame on a `SOCK_SEQPACKET` UNIX socket.

<Callout title="Versions">
The protocol is version 5. The first request on a connection is HELLO; a client and a service of different versions refuse each other with `SCOREAI_EVERSION`, also after a reconnect.
</Callout>

| Command | Code | What it does |
|---|---|---|
| `AIP_C_STATUS` | `0x90` | service status: versions, counters, access, black box |
| `AIP_C_LOAD` | `0x91` | open a session on a model |
| `AIP_C_UNLOAD` | `0x92` | close a session |
| `AIP_C_INVOKE` | `0x93` | run a request with a deadline; the answer is the reply |
| `AIP_C_CANCEL` | `0x94` | cancel a session's request in flight |
| `AIP_C_MODEL_STATS` | `0x95` | per-model latency and monitor counters |
| `AIP_C_PKG` | `0x96` | package lifecycle: register, verify, activate, approve, rollback, remove, shadow |
| `AIP_C_PKG_LIST` | `0x97` | list packages and their states |
| `AIP_C_INVOKE_ASYNC` | `0x98` | start a request; its end is a pulse |
| `AIP_C_COLLECT` | `0x99` | fetch the result of a finished asynchronous request |
| `AIP_C_HELLO` | `0x9A` | first request on a connection: versions |

## One brake request, message by message [#one-brake-request-message-by-message]

<Mermaid chart="sequenceDiagram\n  participant C as Brake loop (priority 30)\n  participant K as QNX kernel\n  participant S as score-aip\n  C->>K: devctl HELLO (protocol version)\n  K->>S: message, received at priority 30\n  S-->>C: MsgReplyv: versions agree\n  C->>S: devctl LOAD perception ^1.0.0\n  S-->>C: a session\n  loop every 20 ms\n    C->>S: devctl INVOKE, TimerTimeout 10 ms\n    S-->>C: MsgReplyv: the decision\n  end\n" />

## The header [#the-header]

```c title="include/aip_proto.h (start)"
/*
 * aip_proto.h - wire protocol between libscoreai and the score-aip service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The same fixed-layout structs travel over both transports:
 *   QNX:   devctl() on /dev/score/aip (message passing, resource manager)
 *   Linux: SOCK_SEQPACKET UNIX socket, one frame per request/reply
 *
 * Variable-length request/reply data (invoke input and output) follows the
 * aip_msg_invoke_t header directly.
 */
#ifndef AIP_PROTO_H
#define AIP_PROTO_H

#include <stdint.h>
#include <stddef.h>

/* Protocol version. 3 (v0.3.0): HELLO handshake, status fields for the
 * version, the safety-lane gate, the ability lockdown and the black box.
 * 4 (v0.5.0): package detail. 5 (v0.6.0): operating-domain monitor fields
 * in the invoke reply and the model statistics, AIP_INV_IN_DOMAIN.
 * A client and a service that speak different versions refuse each other. */
#define AIP_PROTO_VERSION   5u

#define AIP_NAME_MAX        64
#define AIP_VER_MAX         32
#define AIP_PATH_MAX        256
#define AIP_INLINE_MAX      16384u            /* inline input or output bytes  */
#define AIP_SHM_MAX         (64u * 1024 * 1024) /* largest shared input buffer */

/* Command numbers. On QNX they are wrapped in devctl codes below. */
enum aip_cmd {
    AIP_C_STATUS      = 0x90,
    AIP_C_LOAD        = 0x91,
    AIP_C_UNLOAD      = 0x92,
    AIP_C_INVOKE      = 0x93,
    AIP_C_CANCEL      = 0x94,
    AIP_C_MODEL_STATS = 0x95,
    AIP_C_PKG         = 0x96,
    AIP_C_PKG_LIST    = 0x97,
    AIP_C_INVOKE_ASYNC = 0x98,    /* QNX: start a request; its end is a pulse */
    AIP_C_COLLECT     = 0x99,     /* QNX: fetch the result of a finished one */
    AIP_C_HELLO       = 0x9A      /* first request on a connection: versions */
};

/* Criticality domains (deployment configuration decides per model). */
enum aip_domain {
    AIP_DOMAIN_SAFETY = 1,   /* runs at the caller's priority, inline      */
    AIP_DOMAIN_QM     = 2    /* runs on budgeted QM workers (deferred reply) */
};

/* Load flags */
#define AIP_LOAD_DEV            0x1u   /* developer mode: raw backend path      */
#define AIP_LOAD_DEV_SAFETY     0x2u   /* developer mode: put it in the safety domain */

/* Invoke flags */
#define AIP_INV_PARTIAL_OK      0x1u   /* return what is ready when the deadline hits */
#define AIP_INV_INPUT_SHM       0x2u   /* input is in a shared buffer, not inline     */
#define AIP_INV_IN_DOMAIN       0x4u   /* refuse an input outside the trained domain  */
```