/*
 * aip_buf.h — service side of the zero-copy buffers
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_BUF_H
#define AIP_BUF_H

#include <stddef.h>
#include <sys/mman.h>
#include <sys/types.h>

/* Map the sealed buffer behind a single-use handle that client created for
 * this process. Returns NULL if the handle or the object is unacceptable.
 * Release with munmap(ptr, size). */
void *aip_buf_map(shm_handle_t handle, pid_t client, size_t size, int writable);

#endif /* AIP_BUF_H */
