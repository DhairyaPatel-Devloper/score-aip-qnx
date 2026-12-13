#ifndef _QNXSTUB_ERRNO_H
#define _QNXSTUB_ERRNO_H
extern int *__get_errno_ptr(void);
#define errno (*__get_errno_ptr())
#define EOK 0
#define EPERM 1
#define EINTR 4
#define EFAULT 14
#define EBADF 9
#define ENOMEM 12
#define EACCES 13
#define EINVAL 22
#define EPIPE 32
#define ENOSYS 89
#define ETIMEDOUT 260
#define ENOTSUP 48
#define ENOENT 2
#define EIO 5
#define EEXIST 17
#define EFBIG 27
#define ENAMETOOLONG 78
#define ENOTDIR 20
#define EISDIR 21
#define ENOSPC 28
#define ERANGE 34
#define EAGAIN 11
#define ESRCH 3
#define ECONNRESET 254
#define ENOTCONN 257
#define ECONNREFUSED 261
#endif
