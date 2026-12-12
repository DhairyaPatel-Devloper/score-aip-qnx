/*
 * scoreai.h — S-CORE AI Platform client API for QNX 8.0
 *
 * Copyright 2026 Dhairya Patel & contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * First implementation of Eclipse S-CORE's AI Platform feature request.
 * Spec: https://eclipse-score.github.io/score/main/features/ai_platform/
 */

#ifndef SCOREAI_H
#define SCOREAI_H

#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── Error codes ─────────────────────────────────────────────── */
#define SCOREAI_EOK          0   /* Success                      */
#define SCOREAI_ETIMEOUT    -1   /* Deadline expired              */
#define SCOREAI_EDENIED     -2   /* Security policy denied        */
#define SCOREAI_ENOMODEL    -3   /* Model not loaded              */
#define SCOREAI_EBUSY       -4   /* All inference slots occupied   */
#define SCOREAI_EBACKEND    -5   /* Backend error (ORT, etc.)     */
#define SCOREAI_EINVAL      -6   /* Invalid argument              */
#define SCOREAI_ECANCEL     -7   /* Cancelled by caller           */
#define SCOREAI_EINTERNAL   -8   /* Internal service error        */

/* ── Opaque handle ───────────────────────────────────────────── */
typedef struct scoreai_conn *scoreai_t;

/* ── Model descriptor ────────────────────────────────────────── */
typedef struct {
    const char *path;           /* Path to model file (.onnx)    */
    const char *name;           /* Logical name (e.g. "yolo-v8") */
    uint32_t    max_batch;      /* Max batch size (0 = default)  */
    uint32_t    reserved[4];
} scoreai_model_desc_t;

/* ── Model handle ────────────────────────────────────────────── */
typedef uint32_t scoreai_model_id;

/* ── Buffer (zero-copy via sealed shared memory) ─────────────── */
#define SCOREAI_BUF_MAX  (64u * 1024u * 1024u)

typedef struct {
    void       *base;           /* Mapped address (client side)  */
    size_t      size;           /* Size in bytes                 */
    int         _fd;            /* Internal: shared memory object */
} scoreai_buf_t;

/* ── Invoke request ──────────────────────────────────────────── */
typedef struct {
    scoreai_model_id model;     /* Which model to run            */
    scoreai_buf_t    input;     /* Input buffer (zero-copy)      */
    scoreai_buf_t    output;    /* Output buffer (pre-allocated) */
    uint64_t         deadline_ns; /* Abs monotonic ns (0=no deadline) */
    uint32_t         flags;     /* Reserved, set 0               */
    uint32_t         reserved[2];
} scoreai_invoke_t;

/* ── Invoke result ───────────────────────────────────────────── */
typedef struct {
    int         status;         /* SCOREAI_E* code               */
    size_t      output_size;    /* Bytes written to output buf   */
    uint64_t    latency_ns;     /* Wall-clock inference time     */
    uint64_t    reserved[2];
} scoreai_result_t;

/* ── Connection ──────────────────────────────────────────────── */
int  scoreai_open(scoreai_t *conn, const char *devpath);
void scoreai_close(scoreai_t conn);

/* ── Model lifecycle ─────────────────────────────────────────── */
int  scoreai_load(scoreai_t conn, const scoreai_model_desc_t *desc,
                  scoreai_model_id *out_id);
int  scoreai_unload(scoreai_t conn, scoreai_model_id id);

/* ── Buffer management (sealed shared memory) ────────────────── */
/* Anonymous shared memory, sealed so that it cannot be resized. The service
 * maps it directly; nothing is copied. A buffer left zeroed in a request
 * means "none". */
int  scoreai_buf_alloc(scoreai_t conn, size_t size, scoreai_buf_t *buf);
void scoreai_buf_free(scoreai_t conn, scoreai_buf_t *buf);

/* ── Inference ───────────────────────────────────────────────── */
/*
 * Synchronous invoke with optional deadline.
 * If deadline_ns > 0 and the backend exceeds it, the call returns
 * SCOREAI_ETIMEOUT and the backend job is cancelled.
 * Priority inheritance: the service thread runs at the caller's
 * priority for the duration of the invoke.
 */
int  scoreai_invoke(scoreai_t conn, scoreai_invoke_t *req,
                    scoreai_result_t *res);

int  scoreai_cancel(scoreai_t conn, scoreai_model_id model);

/* ── Utility ─────────────────────────────────────────────────── */
uint64_t scoreai_clock_ns(void);           /* CLOCK_MONOTONIC ns  */
uint64_t scoreai_deadline_from_ms(uint32_t ms); /* now + ms       */
const char *scoreai_strerror(int code);

#ifdef __cplusplus
}
#endif

#endif /* SCOREAI_H */
