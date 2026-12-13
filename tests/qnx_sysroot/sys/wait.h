#ifndef _QNXSTUB_SYS_WAIT_H
#define _QNXSTUB_SYS_WAIT_H
#include <sys/types.h>
pid_t waitpid(pid_t, int *, int);
pid_t wait(int *);
#define WIFEXITED(s) (((s) & 0xff) == 0)
#define WEXITSTATUS(s) (((s) >> 8) & 0xff)
#define WIFSIGNALED(s) (((s) & 0xff) != 0 && ((s) & 0xff) != 0x7f)
#define WTERMSIG(s) ((s) & 0x7f)
#define WNOHANG 1
#endif
