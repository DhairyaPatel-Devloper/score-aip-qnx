/*
 * aip_blackbox.c - crash flight recorder (see include/aip_blackbox.h)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "aip_core.h"
#include "aip_blackbox.h"
#include "aip_util.h"
#include "scoreai_version.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static aip_bb_t *g_bb;            /* NULL when recording is off */

static const char *ev_name(uint32_t ev)
{
    switch (ev) {
    case AIP_BB_START:  return "start";
    case AIP_BB_END:    return "end";
    case AIP_BB_LOAD:   return "load";
    case AIP_BB_UNLOAD: return "unload";
    case AIP_BB_DENY:   return "denied";
    case AIP_BB_DOMAIN: return "domain";
    default:            return "?";
    }
}

static const char *st_name(int32_t st)
{
    switch (st) {
    case 0:   return "ok";
    case -1:  return "timeout";
    case -2:  return "denied";
    case -3:  return "no model";
    case -4:  return "busy";
    case -5:  return "runtime error";
    case -6:  return "invalid";
    case -7:  return "cancelled";
    case -9:  return "partial";
    case -10: return "verify failed";
    default:  return "error";
    }
}

static void field(char *dst, size_t cap, const char *src, size_t srclen)
{
    size_t n = strnlen(src, srclen);
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* Copy src into dst[cap]; if it does not fit, keep whole words and end in
 * "...", so a status line never stops in the middle of a word. */
static void fit_words(char *dst, size_t cap, const char *src)
{
    if (!cap) return;
    size_t n = strlen(src);
    if (n < cap) { memcpy(dst, src, n + 1); return; }
    if (cap < 4) { dst[0] = '\0'; return; }
    size_t keep = cap - 4;                             /* room for "..." and the NUL */
    while (keep > 0 && src[keep] != ' ') keep--;       /* cut before a space */
    while (keep > 0 && strchr(" ;,", src[keep - 1])) keep--;
    memcpy(dst, src, keep);
    memcpy(dst + keep, "...", 4);
}

/* The previous instance died without an orderly shutdown: say what it was
 * doing. The whole summary goes to the log and the first lines of a
 * post-mortem file with every event; the status field (summary, slen bytes,
 * 128 on the wire) gets as many whole words of it as fit. */
static void post_mortem(const aip_bb_t *old, const char *how, char *summary, size_t slen)
{
    static aip_bb_entry_t ev[AIP_BB_SLOTS];
    size_t n = aip_bb_snapshot(old, ev, AIP_BB_SLOTS);
    uint64_t end = n ? ev[n - 1].t_ns : old->t_start_ns;
    uint64_t now = aip_now_ns();
    char ver[sizeof(old->version) + 1];
    field(ver, sizeof(ver), old->version, sizeof(old->version));

    /* in flight: started, never ended (match END to START by session) */
    char inflight[192] = "";
    size_t used = 0;
    int n_in = 0, n_shown = 0;
    for (size_t i = 0; i < n; i++) {
        if (ev[i].event != AIP_BB_START) continue;
        int ended = 0;
        for (size_t k = i + 1; k < n && !ended; k++)
            ended = ev[k].event == AIP_BB_END && ev[k].session == ev[i].session;
        if (ended) continue;
        char m[sizeof(ev[i].model) + 1];
        field(m, sizeof(m), ev[i].model, sizeof(ev[i].model));
        n_in++;
        if (n_shown < n_in - 1) continue;               /* one did not fit: the rest are counted */
        int w = snprintf(inflight + used, sizeof(inflight) - used, "%s%s for pid %d",
                         n_shown ? ", " : "", m, (int)ev[i].client_pid);
        if (w > 0 && (size_t)w < sizeof(inflight) - 16 - used) { used += (size_t)w; n_shown++; }
        else inflight[used] = '\0';                    /* never half an entry */
    }
    if (n_shown < n_in)
        snprintf(inflight + used, sizeof(inflight) - used, "%s+%d more", n_shown ? ", " : "", n_in - n_shown);
    char full[384];
    snprintf(full, sizeof(full), "pid %d (v%s) died after %.1f s%s%s; %s%s; last event %.1f ms before this start",
             (int)old->pid, ver[0] ? ver : "?", (double)(end - old->t_start_ns) / 1e9,
             how[0] ? ", " : "", how, n_in ? "in flight: " : "nothing in flight",
             n_in ? inflight : "", now > end ? (double)(now - end) / 1e6 : 0.0);
    fit_words(summary, slen, full);
    aip_log("black box: previous instance %s", full);

    char path[256];
    const char *dir = getenv("SCOREAI_POSTMORTEM_DIR");
    snprintf(path, sizeof(path), "%s/scoreai-postmortem-%d.txt", dir && dir[0] ? dir : "/tmp", (int)old->pid);
    FILE *f = fopen(path, "w");
    if (f) {
        fprintf(f, "score-aip black box of pid %d (v%s), up %.3f s%s%s\n", (int)old->pid,
                ver[0] ? ver : "?", (double)(end - old->t_start_ns) / 1e9, how[0] ? ", " : "", how);
        fprintf(f, "%s\n\nlast %zu events, times relative to the last one:\n", full, n);
    }
    for (size_t i = 0; i < n; i++) {
        char m[sizeof(ev[i].model) + 1], line[256];   /* the longest model name and DOMAIN detail fit */
        field(m, sizeof(m), ev[i].model, sizeof(ev[i].model));
        int w = snprintf(line, sizeof(line), "%9.3f ms  %-6s  %-16s  pid %-7d  session %-4u  %s",
                         -(double)(end - ev[i].t_ns) / 1e6, ev_name(ev[i].event), m,
                         (int)ev[i].client_pid, ev[i].session,
                         ev[i].domain == AIP_DOMAIN_SAFETY ? "safety" : "qm");
        if (w < 0) continue;
        size_t u = (size_t)w < sizeof(line) ? (size_t)w : sizeof(line) - 1;
        if (ev[i].event == AIP_BB_START)
            snprintf(line + u, sizeof(line) - u, "  prio %d", (int)ev[i].prio);
        else if (ev[i].event == AIP_BB_DOMAIN) {
            char d[96];
            aip_bb_domain_desc(&ev[i], d, sizeof(d));
            snprintf(line + u, sizeof(line) - u, "  %s", d);
        }
        else if (ev[i].event == AIP_BB_END)
            snprintf(line + u, sizeof(line) - u, "  %s  %u us", st_name(ev[i].status), ev[i].dur_us);
        else if (ev[i].event != AIP_BB_UNLOAD)
            snprintf(line + u, sizeof(line) - u, "  %s", st_name(ev[i].status));
        if (f) fprintf(f, "%s\n", line);
        AIP_DEBUG("black box: %s", line);
    }
    if (f) {
        fclose(f);
        aip_log("black box: post-mortem written to %s", path);
    }
}

int aip_bb_open(const char *endpoint, char *last_crash, size_t len)
{
    char name[128];
    aip_bb_name(endpoint, name, sizeof(name));
    if (len) last_crash[0] = '\0';
    int fd = shm_open(name, O_RDWR | O_CREAT, 0600);
    if (fd < 0) { aip_log("black box %s: %s (not recording)", name, strerror(errno)); return -1; }
    struct stat sb;
    int fresh = fstat(fd, &sb) != 0 || (size_t)sb.st_size < sizeof(aip_bb_t);
    if (fresh && ftruncate(fd, (off_t)sizeof(aip_bb_t)) != 0) {
        aip_log("black box %s: %s (not recording)", name, strerror(errno));
        close(fd);
        return -1;
    }
    void *p = mmap(NULL, sizeof(aip_bb_t), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (p == MAP_FAILED) { aip_log("black box %s: %s (not recording)", name, strerror(errno)); return -1; }
    aip_bb_t *bb = p;

    if (!fresh && bb->magic == AIP_BB_MAGIC && bb->layout == AIP_BB_LAYOUT && bb->pid != getpid()) {
        if (bb->pid > 0 && kill(bb->pid, 0) == 0) {
            aip_log("black box %s: pid %d is still writing it (not recording)", name, (int)bb->pid);
            munmap(p, sizeof(aip_bb_t));
            return -1;
        }
        if (!bb->clean_exit) {
            const char *how = getenv("SCOREAI_LAST_EXIT");      /* from the supervisor */
            post_mortem(bb, how ? how : "", last_crash, len);
        }
    }
    memset(bb, 0, sizeof(*bb));
    bb->layout = AIP_BB_LAYOUT;
    bb->pid = getpid();
    bb->t_start_ns = aip_now_ns();
    aip_strlcpy(bb->version, SCOREAI_VERSION_STRING, sizeof(bb->version));
    atomic_thread_fence(memory_order_release);
    bb->magic = AIP_BB_MAGIC;
    g_bb = bb;
    aip_log("black box: recording to shared memory %s", name);
    return 0;
}

void aip_bb_record(uint32_t event, int32_t client_pid, uint32_t session, uint32_t domain,
                   const char *model, int32_t status, int32_t prio, uint64_t dur_ns)
{
    aip_bb_t *bb = g_bb;
    if (!bb) return;
    uint64_t i = atomic_fetch_add_explicit(&bb->head, 1, memory_order_relaxed);
    aip_bb_entry_t *e = &bb->e[i % AIP_BB_SLOTS];
    /* The ring went round while another writer, preempted, still fills this
     * slot: drop this event rather than write the slot together with it. */
    uint32_t free_slot = 0;
    if (!atomic_compare_exchange_strong_explicit(&e->busy, &free_slot, 1, memory_order_acquire,
                                                 memory_order_relaxed))
        return;
    atomic_store_explicit(&e->seq, 0, memory_order_relaxed);
    atomic_thread_fence(memory_order_release);
    e->t_ns = aip_now_ns();
    e->event = event;
    e->client_pid = client_pid;
    e->session = session;
    e->domain = domain;
    e->status = status;
    e->prio = prio;
    e->dur_us = (uint32_t)(dur_ns / 1000u);
    memset(e->model, 0, sizeof(e->model));
    if (model) memcpy(e->model, model, strnlen(model, sizeof(e->model) - 1));
    atomic_store_explicit(&e->seq, i + 1, memory_order_release);
    atomic_store_explicit(&e->busy, 0, memory_order_release);
}

/* Orderly shutdown: the next instance has nothing to report. The mapping
 * stays (a request thread may still be recording); the process is exiting. */
void aip_bb_close(void)
{
    aip_bb_t *bb = g_bb;
    if (bb) bb->clean_exit = 1;
}
