/*
 * scoreai_transport_linux.c - client transport for the Linux build
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * One SOCK_SEQPACKET frame per request. When a deadline passes before the
 * reply arrives, the client sends a CANCEL frame naming the request and keeps
 * waiting: the service answers with ETIMEOUT or a partial result, which is
 * what the QNX build gets from the kernel unblock pulse.
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include "aip_proto.h"
#include "aipc.h"

#define CANCEL_GRACE_MS 5000

struct aipc {
    int      fd;
    uint32_t next_id;
};

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int aipc_fd(aipc_t *t)
{
    return t ? t->fd : -1;
}

aipc_t *aipc_open(const char *path, int *err)
{
    if (!path) path = getenv("SCOREAI_SOCKET");
    if (!path) path = "/tmp/scoreai.sock";
    struct sockaddr_un a = { .sun_family = AF_UNIX };
    if (strlen(path) >= sizeof(a.sun_path)) { *err = ENAMETOOLONG; return NULL; }
    strcpy(a.sun_path, path);
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) { *err = errno; return NULL; }
    if (connect(fd, (struct sockaddr *)&a, sizeof(a)) != 0) {
        *err = errno;
        close(fd);
        return NULL;
    }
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

static int send_frame(aipc_t *t, uint32_t cmd, uint32_t id, const void *p, size_t len, int pass_fd)
{
    aip_frame_t f = { cmd, id, (uint32_t)len, 0 };
    struct iovec iov[2] = { { &f, sizeof(f) }, { (void *)p, len } };
    struct msghdr mh = { 0 };
    union { char b[CMSG_SPACE(sizeof(int))]; struct cmsghdr align; } cbuf;
    mh.msg_iov = iov;
    mh.msg_iovlen = len ? 2 : 1;
    if (pass_fd >= 0) {
        memset(&cbuf, 0, sizeof(cbuf));
        mh.msg_control = cbuf.b;
        mh.msg_controllen = sizeof(cbuf.b);
        struct cmsghdr *c = CMSG_FIRSTHDR(&mh);
        c->cmsg_level = SOL_SOCKET;
        c->cmsg_type = SCM_RIGHTS;
        c->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(c), &pass_fd, sizeof(int));
    }
    return sendmsg(t->fd, &mh, MSG_NOSIGNAL) < 0 ? errno : 0;
}

int aipc_call(aipc_t *t, int cmd, void *buf, size_t len, size_t cap, uint64_t deadline_ns, int pass_fd)
{
    if (deadline_ns && now_ns() >= deadline_ns) return ETIMEDOUT;   /* never sent */
    uint32_t id = ++t->next_id;
    if (id == 0) id = ++t->next_id;
    int rc = send_frame(t, (uint32_t)cmd, id, buf, len, pass_fd);
    if (rc) return rc;
    int cancelled = 0;
    uint64_t grace_end = 0;
    uint8_t *rx = malloc(AIP_FRAME_MAX);
    if (!rx) return ENOMEM;
    for (;;) {
        int timeout = -1;
        uint64_t now = now_ns();
        if (deadline_ns && !cancelled) {
            timeout = now >= deadline_ns ? 0 : (int)((deadline_ns - now + 999999) / 1000000);
        } else if (cancelled) {
            timeout = now >= grace_end ? 0 : (int)((grace_end - now) / 1000000);
        }
        struct pollfd p = { t->fd, POLLIN, 0 };
        int pr = poll(&p, 1, timeout);
        if (pr < 0 && errno == EINTR) continue;
        if (pr == 0) {
            if (deadline_ns && !cancelled && now_ns() >= deadline_ns) {
                aip_msg_cancel_t cm = { 0, id, 0, 0 };
                rc = send_frame(t, AIP_C_CANCEL, ++t->next_id, &cm, sizeof(cm), -1);
                if (rc) break;
                cancelled = 1;
                grace_end = now_ns() + (uint64_t)CANCEL_GRACE_MS * 1000000ull;
                continue;
            }
            if (cancelled) { rc = ETIMEDOUT; break; }
            continue;
        }
        ssize_t n = recv(t->fd, rx, AIP_FRAME_MAX, 0);
        if (n <= 0) { rc = n == 0 ? EPIPE : errno; break; }
        aip_frame_t f;
        if ((size_t)n < sizeof(f)) continue;
        memcpy(&f, rx, sizeof(f));
        if (f.request_id != id) continue;          /* stale reply: drop */
        if (f.status) { rc = f.status; break; }
        size_t got = (size_t)n - sizeof(f);
        if (got > cap) got = cap;
        memcpy(buf, rx + sizeof(f), got);
        rc = 0;
        break;
    }
    free(rx);
    return rc;
}

int aipc_buf_alloc(aipc_t *t, size_t size, scoreai_buf_t *b)
{
    (void)t;
    memset(b, 0, sizeof(*b));
    int fd = memfd_create("scoreai-buf", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return errno;
    if (ftruncate(fd, (off_t)size) != 0) { int e = errno; close(fd); return e; }
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) { int e = errno; close(fd); return e; }
    b->base = p;
    b->size = size;
    b->fd = fd;
    b->sealed = 0;
    return 0;
}

int aipc_buf_seal(aipc_t *t, scoreai_buf_t *b)
{
    (void)t;
    if (b->sealed) return 0;
    /* F_SEAL_WRITE needs every writable shared mapping gone: drop ours, seal,
     * map it again read-only. After this the contents can never change. */
    munmap(b->base, b->size);
    b->base = NULL;
    if (fcntl(b->fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) != 0)
        return errno;
    void *p = mmap(NULL, b->size, PROT_READ, MAP_SHARED, b->fd, 0);
    if (p == MAP_FAILED) return errno;
    b->base = p;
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
    (void)server_pid;
    *handle = 0;
    *pass_fd = b->fd;
    return b->fd >= 0 ? 0 : EINVAL;
}

/* Asynchronous requests use QNX pulses and secure events; not on Linux. */
int aipc_event_register(aipc_t *t, void *event)
{
    (void)t;
    (void)event;
    return ENOSYS;
}

void aipc_event_unregister(aipc_t *t, const void *event)
{
    (void)t;
    (void)event;
}
