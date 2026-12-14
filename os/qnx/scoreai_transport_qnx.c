/*
 * scoreai_transport_qnx.c - client transport for QNX OS 8.0
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Each call is one devctlv() on /dev/score/aip: the request goes out from
 * buf[0..len) and the reply comes back into buf[0..cap) (QNX message passing
 * copies straight between the two address spaces; no socket buffers).
 *
 * Deadlines: TimerTimeout(CLOCK_MONOTONIC, SEND|REPLY, SIGEV_UNBLOCK) arms a
 * kernel timeout for the MsgSendv() inside devctlv().
 *  - If it fires while we are SEND-blocked (the service has not received the
 *    request), the kernel unblocks us with ETIMEDOUT: the request never ran.
 *  - If it fires while we are REPLY-blocked, the service's channel has
 *    _NTO_CHF_UNBLOCK, so the kernel sends it an unblock pulse instead and we
 *    stay blocked until it replies. The service stops the job and replies
 *    ETIMEOUT (or a partial result). No torn transaction, no leaked work.
 *
 * Large inputs: anonymous shared memory. For each request the client makes a
 * single-use handle that only the service's PID can open, read-only
 * (shm_create_handle). The service maps it with shm_open_handle().
 * What a read-only handle does not stop is the client changing its own buffer
 * while the service reads it; that can only corrupt the client's own result,
 * because no backend trusts sizes or offsets found inside input data
 * (docs/SECURITY.md). The Linux build seals the memfd against all writes.
 */
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/mman.h>
#include <sys/neutrino.h>

#include "aip_proto.h"
#include "aipc.h"

struct aipc {
    int fd;
};

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static int dcmd_of(int cmd)
{
    switch (cmd) {
    case AIP_C_STATUS:      return AIP_CMD_STATUS;
    case AIP_C_LOAD:        return AIP_CMD_LOAD;
    case AIP_C_UNLOAD:      return AIP_CMD_UNLOAD;
    case AIP_C_INVOKE:      return AIP_CMD_INVOKE;
    case AIP_C_CANCEL:      return AIP_CMD_CANCEL;
    case AIP_C_MODEL_STATS: return AIP_CMD_MODEL_STATS;
    case AIP_C_PKG:         return AIP_CMD_PKG;
    case AIP_C_PKG_LIST:    return AIP_CMD_PKG_LIST;
    case AIP_C_INVOKE_ASYNC: return AIP_CMD_INVOKE_ASYNC;
    case AIP_C_COLLECT:     return AIP_CMD_COLLECT;
    case AIP_C_HELLO:       return AIP_CMD_HELLO;   /* the version handshake */
    default:                return 0;
    }
}

int aipc_fd(aipc_t *t)
{
    return t ? t->fd : -1;
}

aipc_t *aipc_open(const char *path, int *err)
{
    if (!path) path = getenv("SCOREAI_DEVICE");
    if (!path) path = "/dev/score/aip";
    int fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) { *err = errno; return NULL; }
    aipc_t *t = calloc(1, sizeof(*t));
    if (!t) { close(fd); *err = ENOMEM; return NULL; }
    t->fd = fd;
    return t;
}

void aipc_close(aipc_t *t)
{
    if (!t) return;
    close(t->fd);
    free(t);
}

int aipc_call(aipc_t *t, int cmd, void *buf, size_t len, size_t cap, uint64_t deadline_ns, int pass_fd)
{
    (void)pass_fd;                                 /* Linux only */
    int dcmd = dcmd_of(cmd);
    if (!dcmd) return EINVAL;
    if (deadline_ns) {
        uint64_t now = now_ns();
        if (now >= deadline_ns) return ETIMEDOUT;  /* never sent */
        uint64_t left = deadline_ns - now;
        struct sigevent ev;
        SIGEV_UNBLOCK_INIT(&ev);
        TimerTimeout(CLOCK_MONOTONIC, _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY, &ev, &left, NULL);
    }
    iov_t sv, rv;
    SETIOV(&sv, buf, len);
    SETIOV(&rv, buf, cap);
    int info = 0;
    int rc = devctlv(t->fd, dcmd, 1, 1, &sv, &rv, &info);
    if (rc == -1) rc = errno;                      /* either error convention */
    return rc;
}

int aipc_buf_alloc(aipc_t *t, size_t size, scoreai_buf_t *b)
{
    (void)t;
    memset(b, 0, sizeof(*b));
    b->fd = -1;
    int fd = shm_open(SHM_ANON, O_RDWR | O_CREAT, 0600);
    if (fd < 0) return errno;
    if (ftruncate(fd, (off_t)size) != 0) { int e = errno; close(fd); return e; }
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { int e = errno; close(fd); return e; }
    b->base = p;
    b->size = size;
    b->fd = fd;
    return 0;
}

int aipc_buf_seal(aipc_t *t, scoreai_buf_t *b)
{
    (void)t;
    if (b->sealed) return 0;
    /* Our own mapping becomes read-only; the service only ever receives
     * read-only handles. */
    if (mprotect(b->base, b->size, PROT_READ) != 0) return errno;
    b->sealed = 1;
    return 0;
}

void aipc_buf_free(aipc_t *t, scoreai_buf_t *b)
{
    (void)t;
    if (b->base) munmap(b->base, b->size);
    if (b->fd >= 0) close(b->fd);
    memset(b, 0, sizeof(*b));
    b->fd = -1;
}

int aipc_buf_handoff(aipc_t *t, const scoreai_buf_t *b, int32_t server_pid,
                     uint64_t *handle, int *pass_fd)
{
    (void)t;
    shm_handle_t h;
    _Static_assert(sizeof(h) <= sizeof(*handle), "shm_handle_t must fit the wire field");
    *pass_fd = -1;
    *handle = 0;
    if (b->fd < 0 || server_pid <= 0) return EINVAL;
    if (shm_create_handle(b->fd, (pid_t)server_pid, O_RDONLY, &h, 0) != 0) return errno;
    memcpy(handle, &h, sizeof(h));
    return 0;
}

/* A file descriptor is a connection ID on QNX, so the event is bound to the
 * service behind this one: no other server can deliver it. */
int aipc_event_register(aipc_t *t, void *event)
{
    return MsgRegisterEvent((struct sigevent *)event, t->fd) == -1 ? errno : 0;
}

void aipc_event_unregister(aipc_t *t, const void *event)
{
    (void)t;
    (void)MsgUnregisterEvent((const struct sigevent *)event);
}
