#ifndef _QNXSTUB_SYS_STAT_H
#define _QNXSTUB_SYS_STAT_H
#include <sys/types.h>
#include <time.h>
struct stat { uint64_t st_ino; off_t st_size; uint32_t st_dev; uint32_t st_rdev; uid_t st_uid; gid_t st_gid; mode_t st_mode; uint32_t st_nlink; };
#define S_IFCHR 0020000
int fstat(int, struct stat *);
int mkdir(const char *, mode_t);
int stat(const char *, struct stat *);
int lstat(const char *, struct stat *);
int chmod(const char *, mode_t);
#define S_IFMT  0170000
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#endif
