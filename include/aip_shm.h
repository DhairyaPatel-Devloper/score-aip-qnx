/*
 * aip_shm.h — Sealed shared memory buffer management
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_SHM_H
#define AIP_SHM_H

#include <stddef.h>
#include <stdint.h>

#define AIP_SHM_MAX_SIZE  (64 * 1024 * 1024)  /* 64 MiB max per buffer */

typedef struct {
    void    *ptr;       /* Mapped pointer (local to this process)   */
    size_t   size;      /* Allocated size in bytes                  */
    int      fd;        /* Underlying shm file descriptor           */
    uint64_t handle;    /* Transferable handle for IPC              */
    int      sealed;    /* 1 if sealed (read-only)                  */
} aip_shm_buf_t;

/*
 * Allocate a shared memory buffer.
 * On QNX 8.0: creates a typed memory object with shm_create_handle()
 * for zero-copy transfer between processes.
 * Returns 0 on success, -1 on failure.
 */
int  aip_shm_alloc(size_t size, aip_shm_buf_t *buf);

/*
 * Seal a buffer — make it read-only.
 * On QNX 8.0: uses SHMCTL_SEAL to prevent the producer from
 * modifying data after handing it to the AI service.
 * Returns 0 on success.
 */
int  aip_shm_seal(aip_shm_buf_t *buf);

/*
 * Revoke a handle — prevent further mapping by other processes.
 * On QNX 8.0: uses shm_revoke() to invalidate the handle.
 * Returns 0 on success.
 */
int  aip_shm_revoke(aip_shm_buf_t *buf);

/*
 * Free the buffer — unmap, revoke, close.
 */
void aip_shm_free(aip_shm_buf_t *buf);

#endif /* AIP_SHM_H */
