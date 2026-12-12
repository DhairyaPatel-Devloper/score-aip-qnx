/*
 * aip_buf.c — map client buffers passed as QNX shared memory handles
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A client allocates an anonymous shared memory object, seals it, and for
 * each request creates a single-use handle that only this process can open
 * (shm_create_handle). No data is copied and no name appears in /dev/shmem.
 *
 * Two checks protect the service:
 *   - shm_open_handle_pid() fails unless the requesting client created the
 *     handle, so it cannot point us at a buffer some other process shared
 *     with the service (confused deputy).
 *   - the object must be sealed (SHMCTL_SEAL), so nobody can shrink it
 *     while it is mapped and fault us. Sealing does not stop writes: the
 *     client can still change the contents during inference.
 */

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>

#include "aip_buf.h"
#include "aip_proto.h"

void *aip_buf_map(shm_handle_t handle, pid_t client, size_t size, int writable) {
    if (size == 0 || size > AIP_MAX_BUF_SIZE)
        return NULL;

    int fd = shm_open_handle_pid(handle, writable ? O_RDWR : O_RDONLY, client);
    if (fd == -1)
        return NULL;

    void *ptr = NULL;
    struct stat st;
    int flags = shm_ctl(fd, SHMCTL_GET_FLAGS, 0, 0);
    if (flags != -1 && (flags & SHMCTL_SEAL) && fstat(fd, &st) == 0 &&
        st.st_size > 0 && (uint64_t)st.st_size >= size) {
        ptr = mmap(NULL, size, writable ? PROT_READ | PROT_WRITE : PROT_READ,
                   MAP_SHARED, fd, 0);
        if (ptr == MAP_FAILED)
            ptr = NULL;
    }
    close(fd);          /* the mapping keeps the object alive */
    return ptr;
}
