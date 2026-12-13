/*
 * aip_supervise.c - keep the service running: restart it when it dies
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * `score-aip -W ...` runs this loop instead of the service. It starts the
 * service as a child with the same arguments minus -W and waits for it. If the
 * child dies (a signal, or a non-zero exit after it was up for a while), it is
 * started again at once; SCOREAI_SUPERVISED and SCOREAI_RESTARTS in its
 * environment let `scoreai status` and /dev/score/status say so. A clean exit
 * (status 0), or SIGTERM / SIGINT to the supervisor, ends both. A child that
 * keeps failing during start-up is retried with a growing pause and then given
 * up on, so a broken configuration cannot spin.
 *
 * Why this is cheap on QNX: when a resource manager dies, the kernel removes
 * its pathnames and fails its clients' pending messages at once (ESRCH), so
 * the restarted service attaches /dev/score/aip again within milliseconds and
 * clients reconnect on their next call (client/scoreai.c). Every model it
 * serves is loaded again from the verified store.
 */
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "aip_core.h"
#include "aip_util.h"

extern char **environ;

#define FAST_FAIL_NS   1000000000ull     /* a child that dies within 1 s ... */
#define FAST_FAIL_MAX  5                 /* ... five times in a row: give up */

static volatile sig_atomic_t g_stop;
static volatile pid_t g_child;

static void on_term(int sig)
{
    g_stop = 1;
    if (g_child > 0) kill(g_child, sig);
}

static void pause_ms(unsigned ms)
{
    struct timespec ts = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR && !g_stop) {}
}

int aip_supervise(int argc, char **argv)
{
    char **cargv = calloc((size_t)argc + 1, sizeof(char *));
    if (!cargv) return 1;
    int n = 0;
    for (int i = 0; i < argc; i++)
        if (argv[i] && strcmp(argv[i], "-W") != 0) cargv[n++] = argv[i];
    cargv[n] = NULL;
    if (n == 0) {                       /* no program to run (argc 0) */
        free(cargv);
        return 1;
    }
    signal(SIGTERM, on_term);
    signal(SIGINT, on_term);

    unsigned restarts = 0, fast = 0;
    while (!g_stop) {
        char num[16];
        snprintf(num, sizeof(num), "%u", restarts);
        setenv("SCOREAI_SUPERVISED", "1", 1);
        setenv("SCOREAI_RESTARTS", num, 1);
        pid_t pid;
        uint64_t t0 = aip_now_ns();
        int rc = posix_spawnp(&pid, cargv[0], NULL, NULL, cargv, environ);
        if (rc != 0) {
            aip_log("supervisor: cannot start %s: %s", cargv[0], strerror(rc));
            free(cargv);
            return 1;
        }
        g_child = pid;
        if (restarts) aip_log("supervisor: service restarted as pid %d (restart %u)", (int)pid, restarts);
        else aip_log("supervisor: service started as pid %d", (int)pid);
        int status = 0;
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
        g_child = 0;
        if (g_stop) break;
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            aip_log("supervisor: service exited cleanly; stopping");
            break;
        }
        uint64_t up = aip_now_ns() - t0;
        char how[48];                               /* for the next instance's black box report */
        if (WIFSIGNALED(status)) {
            aip_log("supervisor: service pid %d killed by signal %d after %.1f s; restarting", (int)pid,
                    WTERMSIG(status), (double)up / 1e9);
            snprintf(how, sizeof(how), "killed by signal %d", WTERMSIG(status));
        } else {
            aip_log("supervisor: service pid %d exited with status %d after %.1f s; restarting", (int)pid,
                    WEXITSTATUS(status), (double)up / 1e9);
            snprintf(how, sizeof(how), "exit status %d", WEXITSTATUS(status));
        }
        setenv("SCOREAI_LAST_EXIT", how, 1);
        restarts++;
        fast = up < FAST_FAIL_NS ? fast + 1 : 0;
        if (fast >= FAST_FAIL_MAX) {
            aip_log("supervisor: the service failed %u times during start-up; giving up", fast);
            free(cargv);
            return 1;
        }
        if (fast) pause_ms(200u * fast);           /* a crash loop slows down */
    }
    free(cargv);
    return 0;
}
