#ifndef _QNXSTUB_DEVCTL_H
#define _QNXSTUB_DEVCTL_H
#include <sys/types.h>
#include <sys/neutrino.h>
#define _DCMD_MISC 0x05
#define _POSIX_DEVDIR_NONE 0
#define _POSIX_DEVDIR_TO   0x80000000
#define _POSIX_DEVDIR_FROM 0x40000000
#define __DIOF(class, cmd, data)  ((sizeof(data) << 16) + ((class) << 8) + (cmd) + _POSIX_DEVDIR_FROM)
#define __DIOT(class, cmd, data)  ((sizeof(data) << 16) + ((class) << 8) + (cmd) + _POSIX_DEVDIR_TO)
#define __DIOTF(class, cmd, data) ((sizeof(data) << 16) + ((class) << 8) + (cmd) + _POSIX_DEVDIR_TO + _POSIX_DEVDIR_FROM)
int devctl(int filedes, int dcmd, void *dev_data_ptr, size_t n_bytes, int *dev_info_ptr);
int devctlv(int filedes, int dcmd, int sparts, int rparts, const iov_t *sv, const iov_t *rv, int *dev_info_ptr);
#endif
