#ifndef _QNXSTUB_PTHREAD_H
#define _QNXSTUB_PTHREAD_H
#include <sys/types.h>
#include <sched.h>
typedef int pthread_t;
typedef struct { int __flags; size_t __stacksize; void *__stackaddr; void (*__exitfunc)(void *); int __policy; struct sched_param __param; unsigned __guardsize; } pthread_attr_t;
typedef struct { int __count; unsigned __owner; } pthread_mutex_t;
typedef struct { int __count; unsigned __owner; } pthread_cond_t;
typedef struct { int __flags; } pthread_mutexattr_t;
typedef struct { int __flags; } pthread_condattr_t;
#define PTHREAD_MUTEX_INITIALIZER { -0x80000000, 0 }
#define PTHREAD_COND_INITIALIZER { -3, 0 }
typedef struct { int __once; pthread_mutex_t __mutex; } pthread_once_t;
#define PTHREAD_ONCE_INIT { 0, PTHREAD_MUTEX_INITIALIZER }
int pthread_once(pthread_once_t *once_control, void (*init_routine)(void));
#define PTHREAD_EXPLICIT_SCHED 2
#define PTHREAD_INHERIT_SCHED 0
#define PTHREAD_CREATE_DETACHED 1
#define PTHREAD_CREATE_JOINABLE 0
int pthread_create(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
int pthread_join(pthread_t, void **);
int pthread_detach(pthread_t);
pthread_t pthread_self(void);
int pthread_attr_init(pthread_attr_t *);
int pthread_attr_destroy(pthread_attr_t *);
int pthread_attr_setinheritsched(pthread_attr_t *, int);
int pthread_attr_setschedpolicy(pthread_attr_t *, int);
int pthread_attr_setschedparam(pthread_attr_t *, const struct sched_param *);
int pthread_attr_setdetachstate(pthread_attr_t *, int);
int pthread_mutex_init(pthread_mutex_t *, const pthread_mutexattr_t *);
int pthread_mutexattr_init(pthread_mutexattr_t *);
int pthread_mutexattr_destroy(pthread_mutexattr_t *);
int pthread_mutexattr_setprotocol(pthread_mutexattr_t *, int);
#define PTHREAD_PRIO_NONE 0
#define PTHREAD_PRIO_INHERIT 1
#define PTHREAD_PRIO_PROTECT 2
int pthread_mutex_destroy(pthread_mutex_t *);
int pthread_mutex_lock(pthread_mutex_t *);
int pthread_mutex_unlock(pthread_mutex_t *);
int pthread_mutex_trylock(pthread_mutex_t *);
int pthread_cond_init(pthread_cond_t *, const pthread_condattr_t *);
int pthread_cond_destroy(pthread_cond_t *);
int pthread_cond_wait(pthread_cond_t *, pthread_mutex_t *);
int pthread_cond_signal(pthread_cond_t *);
int pthread_cond_broadcast(pthread_cond_t *);
int pthread_setschedparam(pthread_t, int, const struct sched_param *);
int pthread_getschedparam(pthread_t, int *, struct sched_param *);
#endif
