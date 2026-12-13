/*
 * aipc.h - transport interface of the client library (internal)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * os/qnx/scoreai_transport_qnx.c   devctl() + TimerTimeout(), SHM handles
 * os/linux/scoreai_transport_linux.c  SOCK_SEQPACKET, CANCEL on deadline, memfd
 */
#ifndef AIPC_H
#define AIPC_H

#include <stddef.h>
#include <stdint.h>

#include "scoreai.h"

typedef struct aipc aipc_t;

aipc_t *aipc_open(const char *path, int *err);
void    aipc_close(aipc_t *t);
/* The connection's descriptor: a QNX connection ID, a Linux UNIX socket */
int     aipc_fd(aipc_t *t);

/* Send cmd with the request in buf[0..len) and receive the reply into
 * buf[0..cap). deadline_ns 0 = none. pass_fd >= 0: Linux shm fd to send.
 * Returns 0 when a reply arrived, ETIMEDOUT when the deadline passed before
 * the service took the request, another errno on transport failure. */
int     aipc_call(aipc_t *t, int cmd, void *buf, size_t len, size_t cap,
                  uint64_t deadline_ns, int pass_fd);

int     aipc_buf_alloc(aipc_t *t, size_t size, scoreai_buf_t *buf);
int     aipc_buf_seal(aipc_t *t, scoreai_buf_t *buf);
void    aipc_buf_free(aipc_t *t, scoreai_buf_t *buf);
/* Prepare a buffer for one request: QNX makes a single-use handle for the
 * service PID; Linux returns the fd to pass. */
int     aipc_buf_handoff(aipc_t *t, const scoreai_buf_t *buf, int32_t server_pid,
                         uint64_t *handle, int *pass_fd);

/* Asynchronous requests (QNX): register a struct sigevent so that only the
 * service behind this connection may deliver it (MsgRegisterEvent replaces
 * it with a handle), and release it again. Linux: ENOSYS. */
int     aipc_event_register(aipc_t *t, void *event);
void    aipc_event_unregister(aipc_t *t, const void *event);

#endif
