#ifndef _QNXSTUB_SIGNAL_H
#define _QNXSTUB_SIGNAL_H
#include <sys/types.h>
typedef int sig_atomic_t;
#define SIGINT 2
#define SIGPIPE 13
#define SIGTERM 15
typedef void (*sighandler_t)(int);
#define SIG_IGN ((sighandler_t)1)
sighandler_t signal(int, sighandler_t);
union sigval { int sival_int; void *sival_ptr; };
struct sigevent {
    int sigev_notify;
    union { int __sigev_signo; int __sigev_coid; int __sigev_id; } __sigev_un1;
    union sigval sigev_value;
    union { struct { short __sigev_code; short __sigev_priority; } __st; } __sigev_un2;
};
#define SIGEV_UNBLOCK 5
#define SIGEV_UNBLOCK_INIT(__e) ((__e)->sigev_notify = SIGEV_UNBLOCK)
#define SIGKILL 9
int kill(pid_t, int);
#endif
