#ifndef _QNXSTUB_TIME_H
#define _QNXSTUB_TIME_H
#include <sys/types.h>
struct timespec { time_t tv_sec; long tv_nsec; };
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 2
#define CLOCK_PROCESS_CPUTIME_ID 3
#define CLOCK_THREAD_CPUTIME_ID 4
int clock_gettime(clockid_t, struct timespec *);
int nanosleep(const struct timespec *, struct timespec *);
#define TIMER_ABSTIME 0x80000000
int clock_nanosleep(clockid_t, int, const struct timespec *, struct timespec *);
time_t time(time_t *);
#endif
