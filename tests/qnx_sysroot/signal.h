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
#define SIGEV_PULSE 4
#define SIGEV_PULSE_PRIO_INHERIT (-1)
#define SIGEV_FLAG_UPDATEABLE 0x00100000
#define sigev_coid __sigev_un1.__sigev_coid
#define sigev_code __sigev_un2.__st.__sigev_code
#define sigev_priority __sigev_un2.__st.__sigev_priority
#define SIGEV_PULSE_INIT(__e, __f, __p, __c, __v) ((__e)->sigev_notify = SIGEV_PULSE, (__e)->sigev_coid = (__f), \
        (__e)->sigev_priority = (__p), (__e)->sigev_code = (__c), (__e)->sigev_value.sival_ptr = (void *)(__v))
#define SIGEV_MAKE_UPDATEABLE(__e) ((__e)->sigev_notify |= SIGEV_FLAG_UPDATEABLE)
#define SIGKILL 9
#define SIGCHLD 18
#define SIGSTOP 23
#define SIGCONT 25
int kill(pid_t, int);
struct timespec;
typedef struct { long __bits[2]; } sigset_t;
typedef struct { int si_signo; int si_code; int si_errno; } siginfo_t;
#define SIG_BLOCK   0
#define SIG_UNBLOCK 1
#define SIG_SETMASK 2
int sigemptyset(sigset_t *);
int sigaddset(sigset_t *, int);
int sigprocmask(int, const sigset_t *, sigset_t *);
int sigtimedwait(const sigset_t *, siginfo_t *, const struct timespec *);
#endif
