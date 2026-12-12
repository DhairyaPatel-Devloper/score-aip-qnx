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

/* ── devctl command codes ────────────────────────────────────── */
#define AIP_DEVCTL_BASE       __DIOF(_DCMD_MISC, 0x80, int)

#define AIP_CMD_LOAD          __DIOTF(_DCMD_MISC, 0x81, aip_msg_load_t)
#define AIP_CMD_UNLOAD        __DIOTF(_DCMD_MISC, 0x82, aip_msg_unload_t)
#define AIP_CMD_INVOKE        __DIOTF(_DCMD_MISC, 0x83, aip_msg_invoke_t)
#define AIP_CMD_INVOKE_ASYNC  __DIOTF(_DCMD_MISC, 0x84, aip_msg_invoke_t)
#define AIP_CMD_CANCEL        __DIOTF(_DCMD_MISC, 0x85, aip_msg_cancel_t)
#define AIP_CMD_BUF_ALLOC     __DIOTF(_DCMD_MISC, 0x86, aip_msg_buf_t)
#define AIP_CMD_BUF_FREE      __DIOTF(_DCMD_MISC, 0x87, aip_msg_buf_t)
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
    uint64_t input_shm;         /* shm handle for input          */
    size_t   input_size;
    uint64_t output_shm;        /* shm handle for output         */
    size_t   output_capacity;
    uint64_t deadline_ns;       /* 0 = no deadline               */
    uint32_t flags;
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

/* Buffer alloc/free */
typedef struct {
    size_t   size;              /* In: requested / Out: actual   */
    uint64_t shm_handle;        /* Out: sealed shm handle        */
    int      result;
} aip_msg_buf_t;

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
