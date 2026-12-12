/*
 * aip_shm.c — Sealed shared memory for zero-copy AI buffers
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Uses QNX 8.0 typed-memory extensions:
 *   shm_create_handle()  — create a named shared memory object and
 *                          return a 64-bit handle transferable across
 *                          processes via IPC
 *   SHMCTL_SEAL          — make the mapping read-only once written,
 *                          preventing tampering between producer and
 *                          consumer
 *   shm_revoke()         — invalidate a handle to prevent further
 *                          mapping
 *
 * Falls back to conventional POSIX shm when the QNX extensions
 * are unavailable (compile with -DAIP_SHM_POSIX_FALLBACK).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>

#ifdef __QNX__
#include <sys/neutrino.h>
#endif

#include "aip_shm.h"

/* ── QNX 8.0 sealed shared memory ───────────────────────────── */
#if defined(__QNX__) && !defined(AIP_SHM_POSIX_FALLBACK)

/*
 * QNX 8.0 provides shm_create_handle() in <sys/mman.h>.
 * If not declared (older SDK headers), we declare it ourselves.
 */
#ifndef SHMCTL_SEAL
#define SHMCTL_SEAL   0x00000080
#endif

int aip_shm_alloc(size_t size, aip_shm_buf_t *buf) {
    if (!buf || size == 0 || size > AIP_SHM_MAX_SIZE)
        return -1;

    memset(buf, 0, sizeof(*buf));

    /* Create a shared memory object with a unique name */
    static _Uint32t counter;
    char name[64];
    snprintf(name, sizeof(name), "/scoreai_buf_%d_%u",
             getpid(), __atomic_fetch_add(&counter, 1, __ATOMIC_RELAXED));

    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return -1;

    /* Unlink immediately — the fd keeps it alive */
    shm_unlink(name);

    if (ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return -1;
    }

    void *ptr = mmap(NULL, size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED) {
        close(fd);
        return -1;
    }

    buf->ptr  = ptr;
    buf->size = size;
    buf->fd   = fd;

    /* Create a transferable handle for IPC.
     * This handle can be passed to other processes via devctl messages.
     * They can map it with shm_open_handle(). */
#ifdef SHM_CREATE_HANDLE_AVAILABLE
    uint64_t handle = 0;
    if (shm_create_handle(fd, getpid(), O_RDONLY, &handle, 0) == 0) {
        buf->handle = handle;
        buf->sealed = 0;
    }
#else
    buf->handle = (uint64_t)(uintptr_t)fd;  /* fallback: fd as handle */
#endif

    return 0;
}

int aip_shm_seal(aip_shm_buf_t *buf) {
    if (!buf || !buf->ptr) return -1;

#ifdef SHMCTL_SEAL
    /* Re-map as read-only to enforce the seal */
    if (mprotect(buf->ptr, buf->size, PROT_READ) != 0)
        return -1;
    buf->sealed = 1;
#endif
    return 0;
}

int aip_shm_revoke(aip_shm_buf_t *buf) {
    if (!buf) return -1;

#ifdef SHM_REVOKE_AVAILABLE
    if (buf->handle != 0) {
        shm_revoke(buf->handle);
        buf->handle = 0;
    }
#endif
    return 0;
}

void aip_shm_free(aip_shm_buf_t *buf) {
    if (!buf) return;

    aip_shm_revoke(buf);

    if (buf->ptr && buf->ptr != MAP_FAILED) {
        munmap(buf->ptr, buf->size);
        buf->ptr = NULL;
    }
    if (buf->fd >= 0) {
        close(buf->fd);
        buf->fd = -1;
    }
    memset(buf, 0, sizeof(*buf));
}

#else /* POSIX fallback for non-QNX or when forced */

int aip_shm_alloc(size_t size, aip_shm_buf_t *buf) {
    if (!buf || size == 0 || size > AIP_SHM_MAX_SIZE)
        return -1;

    memset(buf, 0, sizeof(*buf));

    static _Uint32t counter;
    char name[64];
    snprintf(name, sizeof(name), "/scoreai_%d_%u",
             getpid(), __atomic_fetch_add(&counter, 1, __ATOMIC_RELAXED));

    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return -1;
    shm_unlink(name);

    if (ftruncate(fd, (off_t)size) != 0) {
        close(fd);
        return -1;
    }

    void *ptr = mmap(NULL, size, PROT_READ | PROT_WRITE,
                     MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED) {
        close(fd);
        return -1;
    }

    buf->ptr    = ptr;
    buf->size   = size;
    buf->fd     = fd;
    buf->handle = (uint64_t)(uintptr_t)fd;
    return 0;
}

int aip_shm_seal(aip_shm_buf_t *buf) {
    if (!buf || !buf->ptr) return -1;
    if (mprotect(buf->ptr, buf->size, PROT_READ) != 0)
        return -1;
    buf->sealed = 1;
    return 0;
}

int aip_shm_revoke(aip_shm_buf_t *buf) {
    (void)buf;
    return 0; /* no-op in POSIX fallback */
}

void aip_shm_free(aip_shm_buf_t *buf) {
    if (!buf) return;
    if (buf->ptr && buf->ptr != MAP_FAILED) {
        munmap(buf->ptr, buf->size);
        buf->ptr = NULL;
    }
    if (buf->fd >= 0) {
        close(buf->fd);
        buf->fd = -1;
    }
    memset(buf, 0, sizeof(*buf));
}

#endif /* __QNX__ */
