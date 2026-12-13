#ifndef _QNXSTUB_UNISTD_H
#define _QNXSTUB_UNISTD_H
#include <sys/types.h>
ssize_t write(int, const void *, size_t);
ssize_t read(int, void *, size_t);
int close(int);
int ftruncate(int, off_t);
pid_t getpid(void);
uid_t getuid(void);
int getopt(int, char *const[], const char *);
extern char *optarg;
extern int optind;
void _exit(int) __attribute__((noreturn));
int unlink(const char *);
int rmdir(const char *);
int fsync(int);
pid_t fork(void);
int setuid(uid_t);
int setgid(gid_t);
int setgroups(int, const gid_t *);
unsigned sleep(unsigned);
uid_t geteuid(void);
gid_t getgid(void);
int access(const char *, int);
#define F_OK 0
#define R_OK 4
#endif
