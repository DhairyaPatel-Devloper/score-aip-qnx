#ifndef _QNXSTUB_SYS_MMAN_H
#define _QNXSTUB_SYS_MMAN_H
#include <sys/types.h>
#define PROT_READ 0x100
#define PROT_WRITE 0x200
#define MAP_SHARED 0x1
#define MAP_FAILED ((void *)-1)
#define SHM_ANON ((const char *)1)
typedef uint64_t shm_handle_t;
void *mmap(void *, size_t, int, int, int, off_t);
int munmap(void *, size_t);
int mprotect(void *, size_t, int);
int shm_open(const char *, int, mode_t);
int shm_unlink(const char *);
/* QNX SDP 8.0 C Library Reference: shm_create_handle(), shm_open_handle() */
int shm_create_handle(int fd, pid_t pid, int flags, shm_handle_t *handlep, unsigned options);
int shm_open_handle(shm_handle_t handle, int flags);
#endif
