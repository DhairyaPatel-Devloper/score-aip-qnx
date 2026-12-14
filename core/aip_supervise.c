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
 * up on, so a broken configuration cannot spin. "During start-up" means
 * before it beat (it beats once its endpoint is up), not "within a second":
 * a service that crashes 300 ms after it began serving comes back at once.
 * A storm of such crashes (a request that kills it, retried at once) is
 * slowed down instead: from the fifth restart within 10 s, each start waits
 * 500 ms, so a broken model cannot turn the supervisor into a CPU hog; the
 * service is never given up on, since it does start.
 * A service that hangs instead of dying (stopped, deadlocked) is caught by
 * alive supervision: it beats into a shared object every 50 ms, and a beat
 * older than SCOREAI_HANG_MS (default 500) gets it killed and restarted
 * (core/aip_heartbeat.h explains why this matters most on QNX). A service
 * that hangs during start-up never beats at all: one that has not beaten
 * SCOREAI_START_MS (default 10 s) after its spawn is killed and counts as a
 * start-up failure.
 *
 * The supervisor sleeps in sigtimedwait() with SIGCHLD blocked, so a death
 * wakes it at once; the timeout is only for the heartbeat check. (It used to
 * poll waitpid() every 50 ms, which put up to 50 ms on every restart.)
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
#include "aip_heartbeat.h"
#include "aip_util.h"

extern char **environ;

#define FAST_FAIL_NS   1000000000ull     /* a child that dies within 1 s ... */
#define FAST_FAIL_MAX  5                 /* ... five times in a row: give up */
#define STORM_N        5                 /* this many restarts of a service that was up ... */
#define STORM_NS       10000000000ull    /* ... within 10 s are a storm: */
#define STORM_PAUSE_MS 500u              /* each further start waits this long (never given up on) */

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

    /* Alive supervision: the service beats into a shared object we own */
    char hb_name[64] = "";
    unsigned hang_ms = aip_hb_hang_ms(), start_ms = aip_hb_start_ms();
    aip_hb_t *hb = aip_hb_create(hb_name, sizeof(hb_name));
    if (!hb)
        aip_log("supervisor: no heartbeat object (%s): a crash is caught, a hang is not", strerror(errno));
    else if (hang_ms)
        aip_log("supervisor: alive supervision on: a beat every %u ms, hang limit %u ms", AIP_HB_PERIOD_MS, hang_ms);

    sigset_t chld;
    sigemptyset(&chld);
    sigaddset(&chld, SIGCHLD);

    unsigned restarts = 0, fast = 0;
    uint64_t recent[STORM_N] = { 0 };          /* times of the last restarts of a service that was up */
    unsigned nrecent = 0;
    while (!g_stop) {
        char num[16];
        snprintf(num, sizeof(num), "%u", restarts);
        setenv("SCOREAI_SUPERVISED", "1", 1);
        setenv("SCOREAI_RESTARTS", num, 1);
        pid_t pid;
        uint64_t t0 = aip_now_ns();
        if (hb) atomic_store(&hb->beat_ns, 0);     /* no beat until the new service starts beating */
        int rc = posix_spawnp(&pid, cargv[0], NULL, NULL, cargv, environ);
        if (rc != 0) {
            aip_log("supervisor: cannot start %s: %s", cargv[0], strerror(rc));
            aip_hb_destroy(hb, hb_name);
            free(cargv);
            return 1;
        }
        g_child = pid;
        if (restarts) aip_log("supervisor: service restarted as pid %d (restart %u)", (int)pid, restarts);
        else aip_log("supervisor: service started as pid %d", (int)pid);
        /* Block SIGCHLD only now, so the child did not inherit it blocked. A
         * child that died before this line is still a zombie for waitpid(). */
        sigprocmask(SIG_BLOCK, &chld, NULL);
        int status = 0;
        unsigned hung_ms = 0, never_up = 0;
        for (;;) {
            pid_t w = waitpid(pid, &status, WNOHANG);
            if (w == pid) break;
            if (w < 0 && errno != EINTR) break;
            /* Sleep until the child changes state (SIGCHLD wakes us at once)
             * or, while watching its beat, until the next beat is due. */
            int watch = hb && (hang_ms || start_ms) && !hung_ms && !never_up && !g_stop;
            struct timespec ts = { watch ? 0 : 1, watch ? (long)AIP_HB_PERIOD_MS * 1000000L : 0 };
            (void)sigtimedwait(&chld, NULL, &ts);      /* EINTR (SIGTERM) or EAGAIN (timeout): look again */
            if (!watch) continue;
            uint64_t beat = atomic_load(&hb->beat_ns), now = aip_now_ns();
            if (!g_stop && !beat && start_ms && now - t0 > (uint64_t)start_ms * 1000000ull) {
                never_up = 1;                     /* hung before its endpoint was up */
                aip_log("supervisor: service pid %d did not come up within %u ms; killing it", (int)pid, start_ms);
                kill(pid, SIGKILL);
            } else if (!g_stop && hang_ms && beat && now > beat && now - beat > (uint64_t)hang_ms * 1000000ull) {
                hung_ms = (unsigned)((now - beat) / 1000000ull);
                aip_log("supervisor: service pid %d stopped answering: no heartbeat for %u ms; killing it",
                        (int)pid, hung_ms);
                kill(pid, SIGKILL);               /* also ends a stopped (SIGSTOP) process */
            }
        }
        g_child = 0;
        sigprocmask(SIG_UNBLOCK, &chld, NULL);      /* the next child starts with it unblocked */
        if (g_stop) break;
        if (WIFEXITED(status) && WEXITSTATUS(status) == 0) {
            aip_log("supervisor: service exited cleanly; stopping");
            break;
        }
        uint64_t up = aip_now_ns() - t0;
        char how[64];                               /* for the next instance's black box report */
        if (hung_ms) {
            aip_log("supervisor: service pid %d hung after %.1f s; restarting", (int)pid, (double)up / 1e9);
            snprintf(how, sizeof(how), "hung, no heartbeat for %u ms", hung_ms);
        } else if (never_up) {
            aip_log("supervisor: service pid %d hung during start-up; restarting", (int)pid);
            snprintf(how, sizeof(how), "hung during start-up, no first beat within %u ms", start_ms);
        } else if (WIFSIGNALED(status)) {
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
        /* A service that beat had its endpoint up: whatever killed it, it was
         * past its start-up, so it is restarted at once (a hang kill always
         * follows beats). Without a heartbeat object only the time since the
         * spawn can tell, so a child that died within FAST_FAIL_NS counts. */
        int was_up = hb ? atomic_load(&hb->beat_ns) != 0 : up >= FAST_FAIL_NS;
        fast = !hung_ms && !was_up ? fast + 1 : 0;
        if (fast >= FAST_FAIL_MAX) {
            aip_log("supervisor: the service failed %u times during start-up; giving up", fast);
            aip_hb_destroy(hb, hb_name);
            free(cargv);
            return 1;
        }
        if (fast) {                                 /* a crash loop slows down */
            aip_log("supervisor: start-up failure %u in a row; next start in %u ms", fast, 200u * fast);
            pause_ms(200u * fast);
        } else {                                    /* it was up: at once, unless it is storming */
            uint64_t now = aip_now_ns();
            recent[nrecent % STORM_N] = now;
            nrecent++;
            uint64_t oldest = recent[nrecent % STORM_N];   /* the first of the last STORM_N */
            if (nrecent >= STORM_N && now - oldest < STORM_NS) {
                aip_log("supervisor: %u restarts in %.1f s; next start in %u ms", STORM_N,
                        (double)(now - oldest) / 1e9, STORM_PAUSE_MS);
                pause_ms(STORM_PAUSE_MS);
            }
        }
    }
    aip_hb_destroy(hb, hb_name);
    free(cargv);
    return 0;
}
