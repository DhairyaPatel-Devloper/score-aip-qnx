#ifndef _QNXSTUB_FCNTL_H
#define _QNXSTUB_FCNTL_H
#include <sys/types.h>
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0x100
#define O_EXCL 0x400
#define O_CLOEXEC 0x20000
int open(const char *, int, ...);
#define O_TRUNC 0x200
#define O_APPEND 0x8
#define O_NOFOLLOW 0x40000
#endif
