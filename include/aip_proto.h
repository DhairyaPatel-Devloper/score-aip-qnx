/*
 * aip_proto.h — Wire protocol for /dev/score/aip
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Messages are sent via MsgSend/MsgReply over the resource manager
 * channel. Each devctl command carries one of the structs below.
 */

#ifndef AIP_PROTO_H
#define AIP_PROTO_H

#include <devctl.h>
#include <stdint.h>
#include <sys/mman.h>

#define AIP_MAX_BUF_SIZE      (64u * 1024u * 1024u)   /* per buffer */

/* aip_msg_invoke_t.flags: which buffer handles are present */
#define AIP_INVOKE_HAS_INPUT   0x1u
#define AIP_INVOKE_HAS_OUTPUT  0x2u

/* ── devctl command codes ──────────────────────────────────────
 * Any command whose reply carries a result must move data both ways
 * (__DIOTF): devctl() does not copy a reply back for __DIOT.
 */
#define AIP_CMD_LOAD          __DIOTF(_DCMD_MISC, 0x81, aip_msg_load_t)
#define AIP_CMD_UNLOAD        __DIOTF(_DCMD_MISC, 0x82, aip_msg_unload_t)
#define AIP_CMD_INVOKE        __DIOTF(_DCMD_MISC, 0x83, aip_msg_invoke_t)
#define AIP_CMD_CANCEL        __DIOTF(_DCMD_MISC, 0x85, aip_msg_cancel_t)
#define AIP_CMD_STATUS        __DIOF(_DCMD_MISC,  0x88, aip_msg_status_t)

/* ── Message structures ─────────────────────────────────────── */

/* Load a model */
typedef struct {
    char     path[256];         /* Path to model file            */
    char     name[64];          /* Logical name                  */
    uint32_t max_batch;
    uint32_t reserved[3];
    /* Reply: model_id written here */
    uint32_t model_id;          /* Out: assigned ID              */
    int      result;            /* Out: SCOREAI_E* code          */
} aip_msg_load_t;

/* Unload a model */
typedef struct {
    uint32_t model_id;
    int      result;
} aip_msg_unload_t;

/* Invoke inference */
typedef struct {
    uint32_t model_id;
    uint32_t flags;             /* AIP_INVOKE_*                  */
    shm_handle_t input_handle;  /* single-use, made for the service */
    size_t   input_size;
    shm_handle_t output_handle;
    size_t   output_capacity;
    uint64_t deadline_ns;       /* 0 = no deadline               */
    /* Reply fields */
    int      result;            /* Out: SCOREAI_E* code          */
    size_t   output_size;       /* Out: bytes written            */
    uint64_t latency_ns;        /* Out: inference wall time      */
} aip_msg_invoke_t;

/* Cancel running inference */
typedef struct {
    uint32_t model_id;
    int      result;
} aip_msg_cancel_t;

/* Service status query */
typedef struct {
    uint32_t loaded_models;
    uint32_t active_invokes;
    uint32_t total_invokes;
    uint32_t total_timeouts;
    uint32_t total_denials;
    int      result;
} aip_msg_status_t;

#endif /* AIP_PROTO_H */
