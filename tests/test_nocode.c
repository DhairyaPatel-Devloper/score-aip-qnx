/*
 * test_nocode.c - score-aip -X on Linux: no new code after start-up
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * A child process locks itself with aip_nocode_lock() (the seccomp filter in
 * os/linux/aip_nocode_linux.c), then tries each way to get new code: memory
 * made executable, executable memory mapped anew, a file mapped as code, a
 * library loaded, another program run, and the same from a thread that
 * existed before the lock. Each must fail; ordinary memory must still work.
 * The child reports one bit per failed check through its exit status.
 *
 *   test_nocode <shared library to try to load after the lock>
 */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include "aip_nocode.h"
#include "test_util.h"

enum {
    B_LOCK      = 1 << 0,   /* aip_nocode_lock() failed */
    B_RW        = 1 << 1,   /* ordinary read-write memory no longer works */
    B_MPROTECT  = 1 << 2,   /* mprotect(PROT_EXEC) was allowed */
    B_MMAP_ANON = 1 << 3,   /* anonymous PROT_EXEC mapping was allowed */
    B_MMAP_FILE = 1 << 4,   /* a file mapped PROT_EXEC was allowed */
    B_DLOPEN    = 1 << 5,   /* a library loaded */
    B_EXECVE    = 1 << 6,   /* another program started */
    B_THREAD    = 1 << 7,   /* a thread from before the lock was not covered */
};

static int g_go[2], g_done[2];

/* Started before the lock; once told to, tries to make a page executable */
static void *early_thread(void *arg)
{
    (void)arg;
    char c;
    if (read(g_go[0], &c, 1) != 1) return NULL;
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    char ok = p != MAP_FAILED && mprotect(p, 4096, PROT_READ | PROT_EXEC) != 0 && errno == EPERM;
    if (write(g_done[1], &ok, 1) != 1) return NULL;
    return NULL;
}

static int child(const char *lib)
{
    int bits = 0;
    pthread_t th;
    if (pipe(g_go) || pipe(g_done) || pthread_create(&th, NULL, early_thread, NULL)) return B_LOCK;
    if (aip_nocode_lock() != 0) return B_LOCK;

    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return B_RW;
    memset(p, 0xc3, 4096);                  /* still ordinary memory */
    if (!(mprotect(p, 4096, PROT_READ | PROT_EXEC) != 0 && errno == EPERM)) bits |= B_MPROTECT;
    void *x = mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (!(x == MAP_FAILED && errno == EPERM)) bits |= B_MMAP_ANON;
    int fd = open(lib, O_RDONLY);
    void *f = fd >= 0 ? mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    if (fd < 0 || !(f == MAP_FAILED && errno == EPERM)) bits |= B_MMAP_FILE;
    if (fd >= 0) close(fd);
    if (dlopen(lib, RTLD_NOW | RTLD_LOCAL) != NULL) bits |= B_DLOPEN;
    char *const av[] = { (char *)"/bin/true", NULL };
    char *const ev[] = { NULL };
    execve("/bin/true", av, ev);            /* returns only if refused */
    if (errno != EPERM) bits |= B_EXECVE;

    char go = 1, ok = 0;
    if (write(g_go[1], &go, 1) != 1 || read(g_done[0], &ok, 1) != 1 || !ok) bits |= B_THREAD;
    pthread_join(th, NULL);
    return bits;
}

/* Does this kernel have seccomp at all? It says so in /proc/self/status.
 * Only its absence skips the test: a filter the kernel refuses is a failure. */
static int kernel_has_seccomp(void)
{
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    int yes = 0;
    while (f && fgets(line, sizeof(line), f))
        if (strncmp(line, "Seccomp:", 8) == 0) yes = 1;
    if (f) fclose(f);
    return yes;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: test_nocode <shared library>\n");
        return 2;
    }
#ifdef AIP_NOCODE_OFF
    printf("test_nocode: skipped (built with NOCODE=0)\n");
    return 0;
#endif
    if (!kernel_has_seccomp()) {
        printf("test_nocode: skipped (this kernel has no seccomp; -X cannot work here)\n");
        return 0;
    }
    /* the same mapping works before the lock, so a refusal below is the lock's */
    void *pre = mmap(NULL, 4096, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(pre != MAP_FAILED, "an executable mapping works before the lock (%s)", strerror(errno));
    if (pre != MAP_FAILED) munmap(pre, 4096);

    pid_t pid = fork();
    if (pid == 0) _exit(child(argv[1]));
    int st = 0;
    CHECK(pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st), "child ran (status %d)", st);
    int b = WIFEXITED(st) ? WEXITSTATUS(st) : 0xff;
    CHECK(!(b & B_LOCK), "aip_nocode_lock() installs the filter");
    CHECK(!(b & B_RW), "ordinary memory still works after the lock");
    CHECK(!(b & B_MPROTECT), "memory cannot be made executable (mprotect: EPERM)");
    CHECK(!(b & B_MMAP_ANON), "no new executable memory (mmap PROT_EXEC: EPERM)");
    CHECK(!(b & B_MMAP_FILE), "no file mapped as code (mmap of %s: EPERM)", argv[1]);
    CHECK(!(b & B_DLOPEN), "so no library loads (dlopen %s fails)", argv[1]);
    CHECK(!(b & B_EXECVE), "no other program runs (execve: EPERM)");
    CHECK(!(b & B_THREAD), "a thread started before the lock is locked too");
    return t_done("test_nocode");
}
