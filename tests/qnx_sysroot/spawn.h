#ifndef _QNXSTUB_SPAWN_H
#define _QNXSTUB_SPAWN_H
#include <sys/types.h>
typedef struct { int __x; } posix_spawn_file_actions_t;
typedef struct { int __x; } posix_spawnattr_t;
int posix_spawnp(pid_t *, const char *, const posix_spawn_file_actions_t *, const posix_spawnattr_t *,
                 char *const [], char *const []);
int posix_spawn(pid_t *, const char *, const posix_spawn_file_actions_t *, const posix_spawnattr_t *,
                char *const [], char *const []);
#endif
