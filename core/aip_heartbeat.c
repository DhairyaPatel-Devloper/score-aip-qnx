/*
 * aip_heartbeat.c - alive supervision (see aip_heartbeat.h)
 * SPDX-License-Identifier: Apache-2.0
 */
#include "aip_core.h"
#include "aip_heartbeat.h"
#include "aip_util.h"

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static aip_hb_t *g_hb;          /* service side: our beat */

static void sleep_ms(unsigned ms)
{
    struct timespec ts = { (time_t)(ms / 1000), (long)(ms % 1000) * 1000000L };
    while (nanosleep(&ts, &ts) != 0 && errno == EINTR) {}
}

static aip_hb_t *map_hb(int fd)
{
    void *p = mmap(NULL, sizeof(aip_hb_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    return p == MAP_FAILED ? NULL : (aip_hb_t *)p;
}

/* Beat while the core is healthy. A request thread never holds the core's
 * lock for long (inference runs outside it), so a lock that stays busy for
 * AIP_HB_STUCK_MS means a deadlock: stop beating and let the supervisor act.
 * trylock never waits, so this thread cannot get stuck itself; a frozen
 * process stops it like every other thread. The probe holds the lock for
 * about a microsecond; it is a priority-inheritance mutex, so a safety
 * request that wants it meanwhile is not held up by this thread's priority. */
static void *hb_thread(void *arg)
{
    aip_core_t *core = arg;
    uint64_t last_ok = aip_now_ns();
    for (;;) {
        uint64_t now = aip_now_ns();
        if (aip_core_lock_probe(core)) last_ok = now;
        if (now - last_ok < (uint64_t)AIP_HB_STUCK_MS * 1000000ull)
            atomic_store(&g_hb->beat_ns, now);
        else
            atomic_fetch_add(&g_hb->stalls, 1);
        sleep_ms(AIP_HB_PERIOD_MS);
    }
    return NULL;
}

int aip_hb_start(aip_core_t *core)
{
    const char *name = getenv(AIP_HB_ENV);
    if (!name || !*name) return 0;
    int fd = shm_open(name, O_RDWR, 0);
    if (fd < 0) {
        aip_log("heartbeat: cannot open %s: %s (no alive supervision)", name, strerror(errno));
        return -1;
    }
    aip_hb_t *hb = map_hb(fd);
    close(fd);
    if (!hb || hb->magic != AIP_HB_MAGIC) {
        aip_log("heartbeat: %s is not a heartbeat object (no alive supervision)", name);
        if (hb) munmap(hb, sizeof(*hb));
        return -1;
    }
    g_hb = hb;
    atomic_store(&hb->pid, (int32_t)getpid());
    atomic_store(&hb->beat_ns, aip_now_ns());
    pthread_t t;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    int rc = pthread_create(&t, &a, hb_thread, core);
    pthread_attr_destroy(&a);
    if (rc != 0) {
        aip_log("heartbeat: cannot start its thread: %s", strerror(rc));
        g_hb = NULL;
        munmap(hb, sizeof(*hb));
        return -1;
    }
    return 1;
}

static unsigned env_ms(const char *name, unsigned dflt)
{
    const char *v = getenv(name);
    if (!v || !*v) return dflt;
    char *end;
    unsigned long ms = strtoul(v, &end, 10);
    if (*end || ms > 600000ul) return dflt;
    return (unsigned)ms;
}

unsigned aip_hb_hang_ms(void) { return env_ms(AIP_HB_HANG_ENV, AIP_HB_HANG_MS); }

/* How long a starting service may take to beat for the first time (it beats
 * once its endpoint is up); 0 turns the check off. */
unsigned aip_hb_start_ms(void) { return env_ms(AIP_HB_START_ENV, AIP_HB_START_MS); }

void aip_hb_desc(char *out, unsigned len)
{
    if (!g_hb) {
        snprintf(out, len, "off (not supervised with -W)");
        return;
    }
    unsigned hang = aip_hb_hang_ms(), start = aip_hb_start_ms();
    char lim[48];
    if (start) snprintf(lim, sizeof(lim), ", start-up limit %u ms", start);
    else snprintf(lim, sizeof(lim), ", no start-up limit");
    if (hang)
        snprintf(out, len, "every %u ms to the supervisor, hang limit %u ms%s (%u beats skipped)",
                 AIP_HB_PERIOD_MS, hang, lim, (unsigned)atomic_load(&g_hb->stalls));
    else
        snprintf(out, len, "every %u ms, hang detection off (SCOREAI_HANG_MS=0)%s", AIP_HB_PERIOD_MS, lim);
}

aip_hb_t *aip_hb_create(char *name, unsigned len)
{
    snprintf(name, len, "/scoreai-hb-%d", (int)getpid());
    shm_unlink(name);
    int fd = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
    if (fd < 0) return NULL;
    if (ftruncate(fd, (off_t)sizeof(aip_hb_t)) != 0) {
        close(fd);
        shm_unlink(name);
        return NULL;
    }
    aip_hb_t *hb = map_hb(fd);
    close(fd);
    if (!hb) {
        shm_unlink(name);
        return NULL;
    }
    memset(hb, 0, sizeof(*hb));
    hb->period_ms = AIP_HB_PERIOD_MS;
    hb->magic = AIP_HB_MAGIC;
    setenv(AIP_HB_ENV, name, 1);
    return hb;
}

void aip_hb_destroy(aip_hb_t *hb, const char *name)
{
    if (hb) munmap(hb, sizeof(*hb));
    if (name && *name) shm_unlink(name);
}
