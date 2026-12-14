/*
 * test_core.c - service core: sessions, deadlines, partial answers, QM queue,
 * cancellation, ownership, quotas, disconnect cleanup, concurrency
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * usage: test_core <planner.aipl>
 */
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>

#include "aip_blackbox.h"
#include "aip_core.h"
#include "aip_monitor.h"
#include "aip_pkg.h"
#include "aip_util.h"
#include "scoreai.h"
#include "test_util.h"

static aip_core_t *core;
static const char *planner_path;

static aip_conn_t *conn_new(int pid)
{
    aip_client_id_t id = { pid, getuid(), getgid() };
    return aip_conn_open(core, &id);
}

static uint32_t load_dev(aip_conn_t *k, const char *rt, const char *path, int domain, int *rc)
{
    aip_msg_load_t m;
    memset(&m, 0, sizeof(m));
    snprintf(m.name, sizeof(m.name), "%s", "dev");
    snprintf(m.dev_backend, sizeof(m.dev_backend), "%s", rt);
    snprintf(m.dev_path, sizeof(m.dev_path), "%s", path);
    m.flags = AIP_LOAD_DEV | (domain == AIP_DOMAIN_SAFETY ? AIP_LOAD_DEV_SAFETY : 0);
    *rc = aip_core_load(core, k, &m);
    return m.session_id;
}

typedef struct {
    aip_job_t job;
    uint8_t out[512];
    pthread_mutex_t mtx;
    pthread_cond_t cv;
    int done;
} tjob_t;

static void tjob_complete(aip_job_t *j)
{
    tjob_t *t = (tjob_t *)j;
    pthread_mutex_lock(&t->mtx);
    t->done = 1;
    pthread_cond_signal(&t->cv);
    pthread_mutex_unlock(&t->mtx);
}

static uint64_t g_key = 1000;

static void tjob_init(tjob_t *t, aip_conn_t *k, uint32_t sess, const void *in, uint32_t in_len,
                      uint64_t deadline, uint32_t flags)
{
    memset(t, 0, sizeof(*t));
    pthread_mutex_init(&t->mtx, NULL);
    pthread_cond_init(&t->cv, NULL);
    t->job.conn = k;
    t->job.key = __atomic_add_fetch(&g_key, 1, __ATOMIC_RELAXED);
    t->job.session_id = sess;
    t->job.in = in;
    t->job.in_len = in_len;
    t->job.out = t->out;
    t->job.out_cap = sizeof(t->out);
    t->job.deadline_ns = deadline;
    t->job.flags = flags;
    t->job.complete = tjob_complete;
}

/* Submit and wait until the job is finished (sync or queued). */
static int run_wait(tjob_t *t)
{
    if (aip_core_submit(core, &t->job) == AIP_SUBMIT_DONE) return t->job.result;
    pthread_mutex_lock(&t->mtx);
    while (!t->done) pthread_cond_wait(&t->cv, &t->mtx);
    pthread_mutex_unlock(&t->mtx);
    return t->job.result;
}

static void test_basic(void)
{
    aip_conn_t *k = conn_new(100);
    int rc;
    uint32_t s = load_dev(k, "aip-stub", "stub:20", AIP_DOMAIN_SAFETY, &rc);
    CHECK_EQ(rc, SCOREAI_EOK, "load stub");
    tjob_t t;
    tjob_init(&t, k, s, "x", 1, 0, 0);
    CHECK_EQ(run_wait(&t), SCOREAI_EOK, "stub ok");
    CHECK(t.job.out_len > 10 && strstr((char *)t.out, "pedestrian"), "stub output");
    CHECK(t.job.latency_ns >= 15000000ull, "stub took %llu ns", (unsigned long long)t.job.latency_ns);
    /* per-thread CPU clock: the stub sleeps, so it costs far less CPU than wall time */
    CHECK(t.job.cpu_ns < t.job.latency_ns / 2, "sleeping stub used %llu ns CPU of %llu ns",
          (unsigned long long)t.job.cpu_ns, (unsigned long long)t.job.latency_ns);
    /* a safety job runs in the submitting thread, so at that thread's priority */
    CHECK(t.job.served_prio >= 0 && t.job.served_prio == aip_platform_cur_prio(), "safety job ran at prio %d",
          t.job.served_prio);

    /* deadline: a 1000 ms job with a 50 ms deadline stops near 50 ms */
    uint32_t slow = load_dev(k, "aip-stub", "stub:1000", AIP_DOMAIN_SAFETY, &rc);
    tjob_init(&t, k, slow, "x", 1, aip_now_ns() + 50000000ull, 0);
    uint64_t t0 = aip_now_ns();
    CHECK_EQ(run_wait(&t), SCOREAI_ETIMEOUT, "deadline");
    uint64_t took = aip_now_ns() - t0;
    CHECK(took < 120000000ull, "stopped after %llu ms", (unsigned long long)(took / 1000000));

    /* already expired deadline: refused before running */
    tjob_init(&t, k, slow, "x", 1, aip_now_ns() - 1, 0);
    CHECK_EQ(run_wait(&t), SCOREAI_ETIMEOUT, "expired deadline");

    /* ownership */
    aip_conn_t *k2 = conn_new(200);
    tjob_init(&t, k2, s, "x", 1, 0, 0);
    CHECK_EQ(run_wait(&t), SCOREAI_EDENIED, "other client cannot use my session");
    CHECK_EQ(aip_core_unload(core, k2, s), SCOREAI_EDENIED, "other client cannot unload");
    CHECK_EQ(aip_core_cancel_session(core, k2, s), SCOREAI_EDENIED, "other client cannot cancel");
    CHECK_EQ(aip_core_unload(core, k, 999999), SCOREAI_ENOMODEL, "unknown session");
    CHECK_EQ(aip_core_unload(core, k, s), SCOREAI_EOK, "unload");
    tjob_init(&t, k, s, "x", 1, 0, 0);
    CHECK_EQ(run_wait(&t), SCOREAI_ENOMODEL, "session gone");
    aip_conn_close(core, k2);
    aip_conn_close(core, k);
}

static void test_quota(void)
{
    aip_conn_t *k = conn_new(300);
    int rc = 0, ok = 0;
    for (int i = 0; i < 4; i++) { load_dev(k, "aip-stub", "stub:1", AIP_DOMAIN_SAFETY, &rc); ok += rc == 0; }
    CHECK_EQ(ok, 4, "four sessions");
    load_dev(k, "aip-stub", "stub:1", AIP_DOMAIN_SAFETY, &rc);
    CHECK_EQ(rc, SCOREAI_EBUSY, "fifth session over the per-client quota");
    aip_msg_status_t st;
    aip_core_status(core, &st);
    CHECK(st.sessions >= 4, "status sessions %u", st.sessions);
    aip_conn_close(core, k);
    aip_core_status(core, &st);
    CHECK_EQ(st.sessions, 0, "disconnect frees idle sessions");
}

typedef struct { tjob_t t; int rc; } bg_t;
static void *bg_run(void *arg) { bg_t *b = arg; b->rc = run_wait(&b->t); return NULL; }

static void test_cancel_and_queue(void)
{
    aip_conn_t *k = conn_new(400);
    int rc;
    uint32_t a = load_dev(k, "aip-stub", "stub:400", AIP_DOMAIN_QM, &rc);
    uint32_t b = load_dev(k, "aip-stub", "stub:400", AIP_DOMAIN_QM, &rc);
    CHECK_EQ(rc, SCOREAI_EOK, "load qm stubs");
    /* A runs on the only QM worker, B waits in the queue */
    tjob_t ta, tb;
    tjob_init(&ta, k, a, "x", 1, 0, 0);
    tjob_init(&tb, k, b, "x", 1, 0, 0);
    CHECK_EQ(aip_core_submit(core, &ta.job), AIP_SUBMIT_QUEUED, "A queued for a worker");
    usleep(20000);
    CHECK_EQ(aip_core_submit(core, &tb.job), AIP_SUBMIT_QUEUED, "B queued");
    aip_msg_status_t st;
    aip_core_status(core, &st);
    CHECK_EQ(st.qm_queue_depth, 1, "B waits");
    /* cancelling a queued job completes it at once, from this thread */
    uint64_t t0 = aip_now_ns();
    CHECK_EQ(aip_core_cancel(core, tb.job.key, AIP_STOP_DEADLINE), 1, "cancel B");
    CHECK(tb.done, "B completed by the cancel");
    CHECK_EQ(tb.job.result, SCOREAI_ETIMEOUT, "queued job timed out");
    CHECK_EQ(tb.job.served_prio, -1, "a job that never ran reports no priority");
    CHECK(aip_now_ns() - t0 < 10000000ull, "queued cancel is immediate");
    /* cancelling the running job stops it at its next check */
    CHECK_EQ(aip_core_cancel(core, ta.job.key, AIP_STOP_CANCEL), 1, "cancel A");
    pthread_mutex_lock(&ta.mtx);
    while (!ta.done) pthread_cond_wait(&ta.cv, &ta.mtx);
    pthread_mutex_unlock(&ta.mtx);
    CHECK_EQ(ta.job.result, SCOREAI_ECANCEL, "running job cancelled");
    CHECK(aip_now_ns() - t0 < 100000000ull, "running cancel within 100 ms");
    CHECK_EQ(aip_core_cancel(core, 424242, AIP_STOP_CANCEL), 0, "unknown key");

    /* busy session: a second request on a session in use is refused */
    bg_t bg;
    tjob_init(&bg.t, k, a, "x", 1, 0, 0);
    pthread_t th;
    pthread_create(&th, NULL, bg_run, &bg);
    usleep(30000);
    tjob_t again;
    tjob_init(&again, k, a, "x", 1, 0, 0);
    CHECK_EQ(run_wait(&again), SCOREAI_EBUSY, "session busy");
    CHECK_EQ(aip_core_cancel_session(core, k, a), SCOREAI_EOK, "explicit cancel by session");
    pthread_join(th, NULL);
    CHECK_EQ(bg.rc, SCOREAI_ECANCEL, "background job cancelled");
    aip_conn_close(core, k);
}

static void test_disconnect_running(void)
{
    aip_conn_t *k = conn_new(500);
    int rc;
    uint32_t s = load_dev(k, "aip-stub", "stub:2000", AIP_DOMAIN_SAFETY, &rc);
    bg_t bg;
    tjob_init(&bg.t, k, s, "x", 1, 0, 0);
    pthread_t th;
    pthread_create(&th, NULL, bg_run, &bg);
    usleep(30000);
    uint64_t t0 = aip_now_ns();
    aip_conn_close(core, k);                /* client dies mid-request */
    pthread_join(th, NULL);
    CHECK_EQ(bg.rc, SCOREAI_ECANCEL, "job of a dead client cancelled");
    CHECK(aip_now_ns() - t0 < 100000000ull, "stopped quickly");
    aip_msg_status_t st;
    aip_core_status(core, &st);
    CHECK_EQ(st.sessions, 0, "orphaned session freed when its job ended");
}

static void test_partial(void)
{
    aip_conn_t *k = conn_new(600);
    int rc;
    uint32_t s = load_dev(k, "aip-native-llm", planner_path, AIP_DOMAIN_QM, &rc);
    CHECK_EQ(rc, SCOREAI_EOK, "load planner (dev)");
    if (rc) { aip_conn_close(core, k); return; }
    const char *scene = "SCENE pedestrian 18m ego 42kmh wet\n";
    tjob_t t;
    tjob_init(&t, k, s, scene, (uint32_t)strlen(scene), 0, AIP_INV_PARTIAL_OK);
    CHECK_EQ(run_wait(&t), SCOREAI_EOK, "full plan");
    t.out[t.job.out_len] = 0;
    CHECK(!strcmp((char *)t.out, "PLAN EMERGENCY BRAKE, sound horn, extra gap on wet road.\n"),
          "plan text: %s", t.out);
    uint64_t full = t.job.latency_ns;
    uint32_t tokens = t.job.progress;
    uint64_t plan_cpu = t.job.cpu_ns;
    /* the deadlines below are fractions of a full plan, so time a warm one:
     * a first run with cold caches (a machine just started) can take twice
     * as long, and later runs then finish inside "75%" and "50%" */
    for (int i = 0; i < 2; i++) {
        tjob_t w;
        tjob_init(&w, k, s, scene, (uint32_t)strlen(scene), 0, 0);
        if (run_wait(&w) == SCOREAI_EOK && w.job.latency_ns < full) full = w.job.latency_ns;
    }
    /* the planner computes, so most of its wall time is CPU time */
    CHECK(plan_cpu > full / 4, "planner used %llu ns CPU of %llu ns", (unsigned long long)plan_cpu,
          (unsigned long long)full);
    /* a deadline at ~75% of the full time returns the beginning of the plan */
    int partial_seen = 0;
    for (int attempt = 0; attempt < 5 && !partial_seen; attempt++) {
        tjob_init(&t, k, s, scene, (uint32_t)strlen(scene), aip_now_ns() + full * 3 / 4, AIP_INV_PARTIAL_OK);
        int r = run_wait(&t);
        if (r == SCOREAI_EPARTIAL) {
            partial_seen = 1;
            t.out[t.job.out_len] = 0;
            CHECK(t.job.out_len > 0 && t.job.progress < tokens, "partial %u of %u tokens", t.job.progress, tokens);
            CHECK(!strncmp((char *)t.out, "PLAN EMERGENCY BRAKE, sound horn, extra gap on wet road.\n",
                           t.job.out_len), "partial is a prefix: %s", t.out);
        }
    }
    CHECK(partial_seen, "got a partial plan at the deadline");
    /* without PARTIAL_OK the same deadline gives a plain timeout */
    tjob_init(&t, k, s, scene, (uint32_t)strlen(scene), aip_now_ns() + full / 2, 0);
    CHECK_EQ(run_wait(&t), SCOREAI_ETIMEOUT, "no partial unless asked");
    /* invalid input */
    tjob_init(&t, k, s, "SCENE \x01\n", 8, 0, 0);
    CHECK_EQ(run_wait(&t), SCOREAI_EINVAL, "character outside the vocabulary");
    /* the model's CPU total includes at least the full plan */
    aip_msg_model_stats_t ms;
    int found = 0;
    for (uint32_t i = 0; !found; i++) {
        memset(&ms, 0, sizeof ms);
        ms.index = i;
        if (aip_core_model_stats(core, &ms) != SCOREAI_EOK) break;
        found = !strncmp(ms.runtime, "aip-native-llm", 14);
    }
    CHECK(found && ms.cpu_ns >= plan_cpu, "model CPU total %llu ns covers one plan (%llu ns)",
          (unsigned long long)ms.cpu_ns, (unsigned long long)plan_cpu);
    CHECK(found && ms.last_prio >= 0, "model records the priority its last request ran at (%d)", ms.last_prio);
    aip_conn_close(core, k);
}

typedef struct { int id; int ok; } stress_t;
static void *stress(void *arg)
{
    stress_t *st = arg;
    aip_conn_t *k = conn_new(1000 + st->id);
    int rc;
    uint32_t s = load_dev(k, "aip-stub", "stub:0", st->id % 2 ? AIP_DOMAIN_QM : AIP_DOMAIN_SAFETY, &rc);
    for (int i = 0; i < 200 && rc == 0; i++) {
        tjob_t t;
        tjob_init(&t, k, s, "x", 1, 0, 0);
        st->ok += run_wait(&t) == SCOREAI_EOK;
        pthread_mutex_destroy(&t.mtx);
        pthread_cond_destroy(&t.cv);
    }
    aip_conn_close(core, k);
    return NULL;
}

static void test_concurrency(void)
{
    pthread_t th[8];
    stress_t st[8];
    for (int i = 0; i < 8; i++) { st[i].id = i; st[i].ok = 0; pthread_create(&th[i], NULL, stress, &st[i]); }
    int ok = 0;
    for (int i = 0; i < 8; i++) { pthread_join(th[i], NULL); ok += st[i].ok; }
    CHECK_EQ(ok, 1600, "8 clients x 200 requests");
    aip_msg_status_t s;
    aip_core_status(core, &s);
    CHECK_EQ(s.sessions, 0, "all sessions freed");
    CHECK_EQ(s.connections, 0, "all connections closed");
}

/* The handshake refuses a client that speaks another protocol. */
static void test_hello(void)
{
    aip_msg_hello_t h;
    memset(&h, 0, sizeof(h));
    h.client_proto = AIP_PROTO_VERSION;
    aip_core_hello(core, &h, NULL);
    CHECK_EQ(h.result, SCOREAI_EOK, "same protocol accepted");
    CHECK_EQ(h.server_proto, AIP_PROTO_VERSION, "server protocol");
    CHECK(!strcmp(h.server_version, SCOREAI_VERSION_STRING), "server version %s", h.server_version);
    CHECK_EQ(h.server_pid, getpid(), "server pid");
    h.client_proto = AIP_PROTO_VERSION - 1;
    aip_core_hello(core, &h, NULL);
    CHECK_EQ(h.result, SCOREAI_EVERSION, "older protocol refused");
}

/* The deployment config decides the domain the safety gate checks. */
static void test_domain_of(void)
{
    aip_msg_load_t m;
    memset(&m, 0, sizeof(m));
    m.flags = AIP_LOAD_DEV | AIP_LOAD_DEV_SAFETY;
    CHECK_EQ(aip_core_domain_of(core, &m), AIP_DOMAIN_SAFETY, "dev load with the safety flag");
    m.flags = AIP_LOAD_DEV;
    CHECK_EQ(aip_core_domain_of(core, &m), AIP_DOMAIN_QM, "dev load without it");
    m.flags = 0;
    snprintf(m.name, sizeof(m.name), "unknown-model");
    CHECK_EQ(aip_core_domain_of(core, &m), AIP_DOMAIN_QM, "unknown workloads get the QM budget");
}

/* Black box: a process dies with a request in flight; the next instance on
 * the same endpoint reports it. Wraparound keeps the newest 64, in order. */
static void test_blackbox(void)
{
    char ep[64], name[128];
    snprintf(ep, sizeof(ep), "/tmp/aip-bb-test.%d", (int)getpid());
    aip_bb_name(ep, name, sizeof(name));
    CHECK(!strchr(name + 1, '/') && !strchr(name, '.'), "shm name %s has no '/' or '.' after the first", name);
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {                         /* the instance that crashes */
        char lc[128];
        if (aip_bb_open(ep, lc, sizeof(lc)) != 0) _exit(3);
        for (uint32_t i = 0; i < 100; i++) {
            aip_bb_record(AIP_BB_START, 4242, i, AIP_DOMAIN_SAFETY, "perception", 0, 30, 0);
            aip_bb_record(AIP_BB_END, 4242, i, AIP_DOMAIN_SAFETY, "perception", 0, 30, 60000);
        }
        aip_bb_record(AIP_BB_DOMAIN, 4242, 3, AIP_DOMAIN_SAFETY, "perception",
                      SCOREAI_MON_CHECKED | SCOREAI_MON_BOUNDS | SCOREAI_MON_NOVEL, 0, 1500000);  /* 1.5x */
        aip_bb_record(AIP_BB_START, 4343, 7, AIP_DOMAIN_QM, "planner", 0, 10, 0);
        _exit(0);                           /* no aip_bb_close(): a crash */
    }
    int st = 0;
    waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0, "child recorded");
    char last[128];
    setenv("SCOREAI_LAST_EXIT", "killed by signal 9", 1);
    setenv("SCOREAI_POSTMORTEM_DIR", "/tmp", 1);
    CHECK_EQ(aip_bb_open(ep, last, sizeof(last)), 0, "open after the crash");
    unsetenv("SCOREAI_LAST_EXIT");
    char want[48];
    snprintf(want, sizeof(want), "pid %d ", (int)pid);
    CHECK(!strncmp(last, want, strlen(want)), "report names the dead pid: %s", last);
    CHECK(strstr(last, "killed by signal 9") != NULL, "report says how it died: %s", last);
    CHECK(strstr(last, "in flight: planner for pid 4343") != NULL, "report names what was in flight: %s", last);
    CHECK(strstr(last, "perception for pid") == NULL, "finished requests are not in flight: %s", last);
    char pm[256];
    snprintf(pm, sizeof(pm), "/tmp/scoreai-postmortem-%d.txt", (int)pid);
    CHECK(access(pm, R_OK) == 0, "post-mortem file %s", pm);
    uint8_t *txt = NULL;
    size_t tn = 0;
    if (aip_read_file(pm, 1u << 20, &txt, &tn) == 0) {
        char *t = calloc(1, tn + 1);
        if (t) memcpy(t, txt, tn);
        CHECK(t && strstr(t, "  domain  ") && strstr(t, "outside the trained domain (bounds; novel, 1.50x the threshold)"),
              "the report says when the input left the trained domain, and why");
        free(t);
        free(txt);
    }
    unlink(pm);
    /* our own ring now: 70 events wrap around, the newest 64 stay in order */
    for (uint32_t i = 0; i < 70; i++) aip_bb_record(AIP_BB_LOAD, 1, i, AIP_DOMAIN_QM, "m", 0, 0, 0);
    int fd = shm_open(name, O_RDONLY, 0);
    CHECK(fd >= 0, "shm_open %s", name);
    if (fd >= 0) {
        aip_bb_t *bb = mmap(NULL, sizeof(aip_bb_t), PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        CHECK(bb != MAP_FAILED, "map");
        if (bb != MAP_FAILED) {
            static aip_bb_entry_t ev[AIP_BB_SLOTS];
            size_t n = aip_bb_snapshot(bb, ev, AIP_BB_SLOTS);
            CHECK_EQ(n, AIP_BB_SLOTS, "a full ring");
            CHECK(n == AIP_BB_SLOTS && ev[0].session == 6 && ev[n - 1].session == 69,
                  "oldest kept is event 6, newest 69 (%u..%u)", n ? ev[0].session : 0, n ? ev[n - 1].session : 0);
            CHECK_EQ(bb->pid, getpid(), "this process writes it now");
            munmap(bb, sizeof(aip_bb_t));
        }
    }
    aip_bb_close();
    shm_unlink(name);
}

/* Eight threads record at once and lap the ring thousands of times: every
 * entry a reader then gets is whole (no slot written by two threads). Under
 * TSan this is the regression test for slot sharing. */
static void *bb_writer(void *arg)
{
    uint32_t t = (uint32_t)(uintptr_t)arg;
    char name[32];
    snprintf(name, sizeof(name), "model-%u", t);
    for (uint32_t i = 0; i < 20000; i++)
        aip_bb_record(AIP_BB_END, (int32_t)t, t * 100000u + i, AIP_DOMAIN_QM, name, 0, (int32_t)t, i);
    return NULL;
}

/* A summary longer than the 128-byte status field (two requests in flight
 * and a hang): the post-mortem file gets all of it, the status field whole
 * words and "...", never a word cut in half ("last event 502.7 ms be"). */
static void test_blackbox_long_summary(void)
{
    char ep[64];
    snprintf(ep, sizeof(ep), "/tmp/aip-bb-long.%d", (int)getpid());
    fflush(NULL);
    pid_t pid = fork();
    if (pid == 0) {
        char lc[128];
        if (aip_bb_open(ep, lc, sizeof(lc)) != 0) _exit(3);
        aip_bb_record(AIP_BB_START, 4242, 1, AIP_DOMAIN_SAFETY, "perception", 0, 30, 0);
        aip_bb_record(AIP_BB_START, 4343, 2, AIP_DOMAIN_QM, "planner", 0, 10, 0);
        _exit(0);                           /* no aip_bb_close() */
    }
    int st = 0;
    waitpid(pid, &st, 0);
    char last[128];
    setenv("SCOREAI_LAST_EXIT", "hung, no heartbeat for 509 ms", 1);
    setenv("SCOREAI_POSTMORTEM_DIR", "/tmp", 1);
    CHECK_EQ(aip_bb_open(ep, last, sizeof(last)), 0, "open after the hang");
    unsetenv("SCOREAI_LAST_EXIT");
    char pm[256], full[512] = "";
    snprintf(pm, sizeof(pm), "/tmp/scoreai-postmortem-%d.txt", (int)pid);
    FILE *f = fopen(pm, "r");
    CHECK(f != NULL, "post-mortem file %s", pm);
    if (f) {
        char head[512];
        if (!fgets(head, sizeof(head), f) || !fgets(full, sizeof(full), f)) full[0] = '\0';
        fclose(f);
        full[strcspn(full, "\n")] = '\0';
    }
    unlink(pm);
    size_t fl = strlen(full), n = strlen(last);
    CHECK(fl >= sizeof(last), "this summary is longer than the status field (%zu chars)", fl);
    CHECK(fl > 17 && !strcmp(full + fl - 17, "before this start"), "the file has all of it: %s", full);
    CHECK(n > 3 && n < sizeof(last) && !strcmp(last + n - 3, "..."), "the status field ends in ...: %s", last);
    CHECK(n > 3 && !strncmp(full, last, n - 3) && strchr(" ;,", full[n - 3]) != NULL,
          "the status field keeps whole words: %s", last);
    char bb[128];
    aip_bb_name(ep, bb, sizeof(bb));
    shm_unlink(bb);
}

static void test_blackbox_concurrent(void)
{
    char ep[64], name[128], last[128];
    snprintf(ep, sizeof(ep), "/tmp/aip-bb-conc.%d", (int)getpid());
    aip_bb_name(ep, name, sizeof(name));
    CHECK_EQ(aip_bb_open(ep, last, sizeof(last)), 0, "open");
    pthread_t th[8];
    for (uintptr_t t = 0; t < 8; t++) pthread_create(&th[t], NULL, bb_writer, (void *)t);
    for (int t = 0; t < 8; t++) pthread_join(th[t], NULL);
    int fd = shm_open(name, O_RDONLY, 0);
    CHECK(fd >= 0, "shm_open %s", name);
    if (fd >= 0) {
        aip_bb_t *bb = mmap(NULL, sizeof(aip_bb_t), PROT_READ, MAP_SHARED, fd, 0);
        close(fd);
        if (bb != MAP_FAILED) {
            static aip_bb_entry_t ev[AIP_BB_SLOTS];
            size_t n = aip_bb_snapshot(bb, ev, AIP_BB_SLOTS);
            int whole = n > 0;
            for (size_t k = 0; k < n; k++) {
                char want[32];
                uint32_t t = (uint32_t)ev[k].client_pid;
                snprintf(want, sizeof(want), "model-%u", t);
                whole &= t < 8 && ev[k].prio == (int32_t)t && ev[k].session / 100000u == t &&
                         !strncmp(ev[k].model, want, sizeof(ev[k].model));
            }
            CHECK(whole, "%zu entries after 160000 concurrent records, each written by one thread", n);
            CHECK(atomic_load(&bb->head) == 160000u, "every record claimed a slot (%llu)",
                  (unsigned long long)atomic_load(&bb->head));
            munmap(bb, sizeof(aip_bb_t));
        }
    }
    aip_bb_close();
    shm_unlink(name);
}

/* Timing admission: the stub-timed fixture sleeps 5 ms a run. With a 1 ms budget
 * activation is refused after the first 20 runs and nothing becomes active;
 * with a 200 ms budget it is admitted. */
static void test_admission(const char *fx)
{
    if (!fx) return;
    char trust[512], pkg[512];
    snprintf(trust, sizeof(trust), "%s/trust", fx);
    snprintf(pkg, sizeof(pkg), "%s/pkgs/stub-timed-1.0.0", fx);
    for (int pass = 0; pass < 2; pass++) {
        char store[200], conf[256], cmd[600], last[160];
        snprintf(store, sizeof(store), "/tmp/aip-adm-test-%d-%d", (int)getpid(), pass);
        snprintf(conf, sizeof(conf), "%s.conf", store);
        FILE *f = fopen(conf, "w");
        CHECK(f != NULL, "write %s", conf);
        if (!f) return;
        fprintf(f, "stub-timed safety budget_us=%d\n", pass ? 200000 : 1000);
        fclose(f);
        aip_core_config_t cfg = { 0 };
        cfg.store_dir = store;
        cfg.trust_dir = trust;
        cfg.deploy_conf = conf;
        cfg.max_sessions_per_conn = 4;
        cfg.qm = (aip_qm_sched_t){ .workers = 1, .hi_prio = 10, .lo_prio = 2, .budget_us = 20000, .period_us = 100000 };
        aip_core_t *k = aip_core_create(&cfg);
        CHECK(k != NULL, "core with store %s", store);
        if (!k) return;
        aip_msg_pkg_t m;
        memset(&m, 0, sizeof(m));
        m.op = AIP_PKG_REGISTER;
        aip_strlcpy(m.path, pkg, sizeof(m.path));
        CHECK_EQ(aip_core_pkg(k, &m), SCOREAI_EOK, "register the stub package");
        char name[AIP_NAME_MAX], ver[AIP_VER_MAX];
        snprintf(name, sizeof(name), "%s", m.out_name);
        snprintf(ver, sizeof(ver), "%s", m.out_version);
        memset(&m, 0, sizeof(m));
        m.op = AIP_PKG_VERIFY;
        snprintf(m.name, sizeof(m.name), "%s", name);
        snprintf(m.version, sizeof(m.version), "%s", ver);
        CHECK_EQ(aip_core_pkg(k, &m), SCOREAI_EOK, "verify it");
        m.op = AIP_PKG_ACTIVATE;
        uint64_t t0 = aip_now_ns();
        int rc = aip_core_pkg(k, &m);
        double ms = (double)(aip_now_ns() - t0) / 1e6;
        aip_core_last_admission(k, last, sizeof(last));
        if (pass == 0) {
            CHECK_EQ(rc, SCOREAI_EVERIFY, "a 5 ms model is refused against a 1 ms budget");
            CHECK_EQ(m.pkg_error, AIP_PKGE_BUDGET_EXCEEDED, "with BUDGET_EXCEEDED");
            CHECK(strncmp(m.detail, "refused: p99 ", 13) == 0 && strstr(m.detail, ", 20 runs"),
                  "the detail says refused after the first 20 runs: %s", m.detail);
            CHECK(ms < 600, "refusing took %.0f ms (the median was clear after 20 runs)", ms);
            CHECK(strstr(last, "stub-timed 1.0.0 refused") != NULL, "status keeps it: %s", last);
        } else {
            CHECK_EQ(rc, SCOREAI_EOK, "admitted against a 200 ms budget");
            CHECK(strncmp(m.detail, "admitted: p99 ", 14) == 0, "the detail says admitted: %s", m.detail);
        }
        aip_core_destroy(k);
        snprintf(cmd, sizeof(cmd), "rm -rf '%s' '%s'", store, conf);
        CHECK(system(cmd) == 0, "clean up %s", store);
    }
}

/* The operating-domain monitor against the vectors tools/train/fit_monitor.py
 * wrote with the Python reference: same flags, same novelty score. */
#define MON_SRC "models/src/perception-1.0.0/"
/* The monitor parser against mutated files: byte flips, header fields set
 * to extremes, truncation, junk appended. The file is parsed only after the
 * package's signature and hashes passed, so this is defence in depth: a
 * signed but malformed monitor (a bug in the fitting tool) must be refused
 * or work, never crash. A deterministic generator, so a failure repeats. */
static uint32_t fz_state = 2026u;
static uint32_t fz(void) { fz_state = fz_state * 1103515245u + 12345u; return fz_state >> 1; }

static void test_monitor_parser_fuzz(void)
{
    uint8_t *orig = NULL;
    size_t n = 0;
    if (aip_read_file(MON_SRC "monitor.aipm", 1u << 20, &orig, &n) != 0) { CHECK(0, "read monitor.aipm"); return; }
    static const uint32_t extreme[] = { 0, 1, 2, 16, 17, 63, 64, 65, 66, 0x7fffffffu, 0x80000000u, 0xffffffffu };
    uint8_t *b = malloc(n + 64);
    int accepted = 0, refused = 0, checked_ok = 1, left = 0;
    const int rounds = 3000;
    for (int r = 0; b && r < rounds; r++) {
        memcpy(b, orig, n);
        size_t len = n;
        switch (fz() % 5) {
        case 0:                                         /* a few random bytes */
            for (int k = 1 + (int)(fz() % 8); k > 0; k--) b[fz() % n] = (uint8_t)fz();
            break;
        case 1: {                                       /* a header or group field to an extreme */
            size_t off = 4 * (fz() % 40);
            uint32_t v = extreme[fz() % (sizeof(extreme) / sizeof(extreme[0]))];
            memcpy(b + off, &v, 4);
            break;
        }
        case 2:                                         /* truncated */
            len = fz() % n;
            break;
        case 3:                                         /* junk after the end */
            for (size_t k = 0; k < 64; k++) b[n + k] = (uint8_t)fz();
            len = n + 1 + fz() % 64;
            break;
        default: {                                      /* the network length field near the end */
            size_t off = n - 4 * (1 + fz() % 64);
            uint32_t v = extreme[fz() % (sizeof(extreme) / sizeof(extreme[0]))];
            memcpy(b + off, &v, 4);
            break;
        }
        }
        aip_monitor_t *m = NULL;
        if (aip_monitor_load(b, len, 65, &m) != 0) {
            if (m) left++;                              /* a refused file must leave no monitor */
            refused++;
            continue;
        }
        accepted++;
        aip_monitor_state_t *st = aip_monitor_state_new(m);
        float x[65];
        for (int i = 0; i < 65; i++) x[i] = (float)(fz() % 4000) / 37.0f;
        x[fz() % 65] = (fz() & 1) ? NAN : INFINITY;
        aip_monitor_result_t res;
        const void *copy = NULL;
        if (!st || aip_monitor_check(m, st, x, sizeof(x), &res, &copy) != 0 || !(res.flags & AIP_MON_CHECKED))
            checked_ok = 0;
        aip_monitor_state_free(st);
        aip_monitor_free(m);
    }
    CHECK(accepted + refused == rounds, "%d mutated monitor files: %d refused, %d accepted", rounds, refused, accepted);
    CHECK(refused > rounds / 4, "most structural damage is refused (%d of %d)", refused, rounds);
    CHECK(checked_ok, "every file that was accepted checks inputs (NaN and infinities included)");
    CHECK_EQ(left, 0, "no refused file leaves a monitor behind");
    printf("  monitor parser fuzz: %d mutated files, %d refused, %d accepted and checked\n", rounds, refused, accepted);
    free(b);
    free(orig);
}

static void test_monitor_unit(void)
{
    uint8_t *b = NULL, *tv = NULL;
    size_t n = 0, tvn = 0;
    CHECK(aip_read_file(MON_SRC "monitor.aipm", 1u << 20, &b, &n) == 0, "read monitor.aipm");
    CHECK(aip_read_file(MON_SRC "monitor_testvec.bin", 1u << 20, &tv, &tvn) == 0, "read monitor_testvec.bin");
    if (!b || !tv) { free(b); free(tv); return; }
    aip_monitor_t *m = NULL, *bad = NULL;
    CHECK_EQ(aip_monitor_load(b, n, 65, &m), 0, "the perception monitor loads for a 65-input model");
    CHECK(aip_monitor_load(b, n, 64, &bad) != 0 && !bad, "refused for a 64-input model");
    CHECK(aip_monitor_load(b, n - 1, 65, &bad) != 0 && !bad, "a truncated file is refused");
    b[0] ^= 1;
    CHECK(aip_monitor_load(b, n, 65, &bad) != 0 && !bad, "a wrong magic is refused");
    b[0] ^= 1;
    uint32_t last0;
    memcpy(&last0, b + 20, 4);                    /* group 0: first at 16, last at 20 */
    uint32_t big = 70;
    memcpy(b + 20, &big, 4);
    CHECK(aip_monitor_load(b, n, 65, &bad) != 0 && !bad, "a group past the last input is refused");
    memcpy(b + 20, &last0, 4);
    if (!m) { free(b); free(tv); return; }
    CHECK(aip_monitor_bytes(m) > 0, "it reports its size");

    uint32_t k, dim;
    memcpy(&k, tv, 4);
    memcpy(&dim, tv + 4, 4);
    CHECK(dim == 65 && tvn == 8 + (size_t)k * (dim * 4 + 8), "test vector layout");
    const uint8_t *xs = tv + 8, *fl = xs + (size_t)k * dim * 4, *ra = fl + (size_t)k * 4;
    aip_monitor_state_t *st = aip_monitor_state_new(m);
    CHECK(st != NULL, "per-session state");
    float x[65];
    aip_monitor_result_t r;
    const void *checked = NULL;
    for (uint32_t i = 0; st && dim == 65 && i < k; i++) {
        uint32_t want;
        float ratio;
        memcpy(x, xs + (size_t)i * dim * 4, sizeof(x));
        memcpy(&want, fl + i * 4, 4);
        memcpy(&ratio, ra + i * 4, 4);
        CHECK_EQ(aip_monitor_check(m, st, x, sizeof(x), &r, &checked), 0, "check example");
        CHECK((r.flags & AIP_MON_CHECKED) != 0, "example %u: the checked flag is set", i);
        CHECK_EQ(r.flags & (AIP_MON_BOUNDS | AIP_MON_NOVEL), want, "example flags as in Python");
        CHECK(fabsf(r.novelty - ratio) <= 1e-3f * fmaxf(1.0f, ratio),
              "example %u: novelty %.5f, Python %.5f", i, r.novelty, ratio);
        CHECK(checked && checked != (const void *)x && memcmp(checked, x, sizeof(x)) == 0,
              "example %u: the model gets a private copy of exactly the checked bytes", i);
    }
    if (st && dim == 65 && k >= 3) {
        memcpy(x, xs, sizeof(x));                 /* example 0: clean, in the training distribution */
        aip_monitor_check(m, st, x, sizeof(x), &r, &checked);
        CHECK(r.detail[0] == '\0' && r.novelty < 1.0f, "clean input: no detail (%s)", r.detail);
        x[10] = 0.0f;                             /* 0 = no return on a range beam */
        aip_monitor_check(m, st, x, sizeof(x), &r, &checked);
        CHECK(!(r.flags & AIP_MON_BOUNDS), "a range beam with no return is not out of bounds");
        memcpy(x, xs, sizeof(x));
        x[64] = 0.0f;                             /* standing still: the speed is a real value */
        aip_monitor_check(m, st, x, sizeof(x), &r, &checked);
        CHECK((r.flags & AIP_MON_BOUNDS) && strstr(r.detail, "ego_speed 0.00 m/s below the trained 2.92"),
              "standing still is outside the trained speeds: %s", r.detail);
        x[64] = 41.2f;
        aip_monitor_check(m, st, x, sizeof(x), &r, &checked);
        CHECK((r.flags & AIP_MON_BOUNDS) && strstr(r.detail, "ego_speed 41.20 m/s above the trained 35.08"),
              "41.2 m/s: %s", r.detail);
        memcpy(x, xs, sizeof(x));
        x[10] = NAN;
        aip_monitor_check(m, st, x, sizeof(x), &r, &checked);
        CHECK((r.flags & AIP_MON_BOUNDS) && strstr(r.detail, "range[10] is not a number"),
              "NaN is out of bounds: %s", r.detail);
        memcpy(x, xs + 5 * 65 * 4, sizeof(x));    /* example 5: spray, caught by novelty only */
        aip_monitor_check(m, st, x, sizeof(x), &r, &checked);
        CHECK(strncmp(r.detail, "novelty ", 8) == 0, "novelty detail: %s", r.detail);
        CHECK_EQ(aip_monitor_check(m, st, x, sizeof(x) - 4, &r, &checked), -1, "a wrong input size");
        CHECK_EQ(r.flags, 0, "no flags for a wrong size");
    }
    aip_monitor_state_free(st);
    aip_monitor_free(m);
    free(b);
    free(tv);
}

/* The monitor inside the service: the signed perception package from the
 * fixtures, a clean scan and one at 38 m/s, in report mode (answers and
 * flags), per request (SCOREAI_F_IN_DOMAIN refuses) and enforced by the
 * deployment rule (refused for every client). */
/* The black box keeps each change of a session's verdict, not each scan:
 * one DOMAIN event when its input went outside, one when it came back. */
static void check_domain_events(const char *ep, uint32_t session)
{
    char name[128];
    aip_bb_name(ep, name, sizeof(name));
    int fd = shm_open(name, O_RDONLY, 0);
    CHECK(fd >= 0, "black box %s", name);
    if (fd < 0) return;
    aip_bb_t *bb = mmap(NULL, sizeof(aip_bb_t), PROT_READ, MAP_SHARED, fd, 0);
    close(fd);
    if (bb == MAP_FAILED) { CHECK(0, "map %s", name); return; }
    static aip_bb_entry_t ev[AIP_BB_SLOTS];
    size_t n = aip_bb_snapshot(bb, ev, AIP_BB_SLOTS);
    int seen = 0;
    aip_bb_entry_t first, second;
    memset(&first, 0, sizeof(first));
    memset(&second, 0, sizeof(second));
    for (size_t i = 0; i < n; i++) {
        if (ev[i].event != AIP_BB_DOMAIN || ev[i].session != session) continue;
        if (seen == 0) first = ev[i];
        else if (seen == 1) second = ev[i];
        seen++;
    }
    CHECK_EQ(seen, 2, "two changes of the verdict recorded, not one per scan");
    char d[96];
    aip_bb_domain_desc(&first, d, sizeof(d));
    CHECK((first.status & AIP_MON_BOUNDS) && !strcmp(d, "outside the trained domain (bounds)"),
          "first it went outside, on its bounds alone (novelty is no reason here): %s", d);
    aip_bb_domain_desc(&second, d, sizeof(d));
    CHECK(second.status == 0 && !strcmp(d, "back inside the trained domain"), "then it came back: %s", d);
    munmap(bb, sizeof(aip_bb_t));
    shm_unlink(name);
}

static void test_monitor_core(const char *fx)
{
    if (!fx) return;
    uint8_t *tv = NULL;
    size_t tvn = 0;
    if (aip_read_file(MON_SRC "monitor_testvec.bin", 1u << 20, &tv, &tvn) != 0) {
        CHECK(0, "read monitor_testvec.bin");
        return;
    }
    float clean[65], fast[65];
    memcpy(clean, tv + 8, sizeof(clean));                 /* example 0: in the training data */
    memcpy(fast, tv + 8 + sizeof(clean), sizeof(fast));   /* example 1: 38.08 m/s */
    free(tv);
    char trust[512], pkg[512];
    snprintf(trust, sizeof(trust), "%s/trust", fx);
    snprintf(pkg, sizeof(pkg), "%s/pkgs/perception-1.0.0", fx);
    for (int enforce = 0; enforce < 2; enforce++) {
        char store[200], conf[256], cmd[600];
        snprintf(store, sizeof(store), "/tmp/aip-mon-test-%d-%d", (int)getpid(), enforce);
        snprintf(conf, sizeof(conf), "%s.conf", store);
        FILE *f = fopen(conf, "w");
        CHECK(f != NULL, "write %s", conf);
        if (!f) return;
        fprintf(f, "perception safety budget_us=50000%s\n", enforce ? " monitor=enforce" : "");
        fclose(f);
        aip_core_config_t cfg = { 0 };
        cfg.store_dir = store;
        cfg.trust_dir = trust;
        cfg.deploy_conf = conf;
        cfg.max_sessions_per_conn = 4;
        char bbep[96];                     /* report mode records into a black box of its own */
        snprintf(bbep, sizeof(bbep), "/tmp/aip-mon-bb.%d", (int)getpid());
        if (!enforce) cfg.endpoint = bbep;
        core = aip_core_create(&cfg);
        CHECK(core != NULL, "core with store %s", store);
        if (!core) return;
        aip_msg_pkg_t m;
        memset(&m, 0, sizeof(m));
        m.op = AIP_PKG_REGISTER;
        aip_strlcpy(m.path, pkg, sizeof(m.path));
        CHECK_EQ(aip_core_pkg(core, &m), SCOREAI_EOK, "register perception");
        m.op = AIP_PKG_VERIFY;
        snprintf(m.name, sizeof(m.name), "%s", "perception");
        snprintf(m.version, sizeof(m.version), "%s", "1.0.0");
        CHECK_EQ(aip_core_pkg(core, &m), SCOREAI_EOK, "verify it");
        m.op = AIP_PKG_ACTIVATE;
        CHECK_EQ(aip_core_pkg(core, &m), SCOREAI_EOK, "activate it");
        CHECK(strncmp(m.detail, "admitted: ", 10) == 0 && strstr(m.detail, "model + monitor"),
              "the timing admission measured the model with its domain monitor: %s", m.detail);
        aip_conn_t *k = conn_new(300);
        aip_msg_load_t lm;
        memset(&lm, 0, sizeof(lm));
        snprintf(lm.name, sizeof(lm.name), "%s", "perception");
        CHECK_EQ(aip_core_load(core, k, &lm), SCOREAI_EOK, "load perception with its monitor");
        tjob_t t;
        tjob_init(&t, k, lm.session_id, clean, sizeof(clean), 0, 0);
        CHECK_EQ(run_wait(&t), SCOREAI_EOK, "a scan from the training distribution");
        CHECK_EQ(t.job.mon_flags, AIP_MON_CHECKED, "checked and inside the trained domain");
        CHECK_EQ(t.job.out_len, 16, "four class scores");
        tjob_init(&t, k, lm.session_id, fast, sizeof(fast), 0, 0);
        int rc = run_wait(&t);
        if (!enforce) {
            CHECK_EQ(rc, SCOREAI_EOK, "report mode: the model still answers at 38 m/s");
            CHECK((t.job.mon_flags & AIP_MON_BOUNDS) &&
                  strstr(t.job.mon_detail, "ego_speed 38.08 m/s above the trained 35.08"),
                  "and the answer is flagged: %s", t.job.mon_detail);
            CHECK_EQ(t.job.out_len, 16, "with its output");
            tjob_init(&t, k, lm.session_id, fast, sizeof(fast), 0, AIP_INV_IN_DOMAIN);
            CHECK_EQ(run_wait(&t), SCOREAI_EDOMAIN, "a request for the trained domain only is refused");
            CHECK_EQ(t.job.out_len, 0, "without output");
            CHECK_EQ(t.job.served_prio, -1, "the model did not run");
            tjob_init(&t, k, lm.session_id, clean, sizeof(clean), 0, 0);
            CHECK_EQ(run_wait(&t), SCOREAI_EOK, "back to a scan from the training distribution");
            check_domain_events(bbep, lm.session_id);
        } else {
            CHECK_EQ(rc, SCOREAI_EDOMAIN, "monitor=enforce refuses it for every client");
            CHECK((t.job.mon_flags & AIP_MON_BOUNDS) && t.job.mon_detail[0], "and says why: %s",
                  t.job.mon_detail);
        }
        aip_msg_model_stats_t ms;
        memset(&ms, 0, sizeof(ms));
        CHECK_EQ(aip_core_model_stats(core, &ms), SCOREAI_EOK, "model statistics");
        CHECK(ms.monitored == 1 && ms.mon_enforce == (uint32_t)enforce, "monitored %u, enforce %u",
              ms.monitored, ms.mon_enforce);
        CHECK_EQ(ms.mon_checked, enforce ? 2 : 4, "requests checked");
        CHECK_EQ(ms.mon_bounds, enforce ? 1 : 2, "outside the trained bounds");
        CHECK_EQ(ms.mon_refused, 1, "refused");
        CHECK(strstr(ms.mon_last, "ego_speed") != NULL, "the latest detail: %s", ms.mon_last);
        aip_conn_close(core, k);
        aip_core_destroy(core);
        core = NULL;
        snprintf(cmd, sizeof(cmd), "rm -rf '%s' '%s'", store, conf);
        CHECK(system(cmd) == 0, "clean up %s", store);
    }
}

/* Shadow mode: a verified version runs on copies of the active version's
 * requests in the QM lane, never answers, and is compared with it; a rule can
 * ask for N compared frames before the version may be activated. */
static int pkg_op(aip_core_t *k, uint32_t op, const char *name, const char *version, aip_msg_pkg_t *m)
{
    memset(m, 0, sizeof(*m));
    m->op = op;
    snprintf(m->name, sizeof(m->name), "%s", name);
    snprintf(m->version, sizeof(m->version), "%s", version);
    return aip_core_pkg(k, m);
}

static long report_field(const char *detail, const char *key)
{
    char want[32];
    snprintf(want, sizeof(want), " %s=", key);
    char padded[200];
    snprintf(padded, sizeof(padded), " %s", detail);
    const char *p = strstr(padded, want);
    return p ? strtol(p + strlen(want), NULL, 10) : -1;
}

static long shadow_frames_seen(aip_core_t *k, const char *name, aip_msg_pkg_t *m)
{
    for (int i = 0; i < 300; i++) {             /* the QM worker catches up within 3 s */
        pkg_op(k, AIP_PKG_SHADOW, name, "?", m);
        long n = report_field(m->detail, "n"), queued = report_field(m->detail, "queued");
        if (queued == 0) return n;
        usleep(10000);
    }
    return report_field(m->detail, "n");
}

static void test_shadow(const char *fx)
{
    if (!fx) return;
    char p10[512], p11[512], pl10[512], pl11[512], trust[512];
    snprintf(p10, sizeof(p10), "%s/pkgs/perception-1.0.0", fx);
    snprintf(p11, sizeof(p11), "%s/pkgs/perception-1.1.0", fx);
    snprintf(pl10, sizeof(pl10), "%s/pkgs/planner-1.0.0", fx);
    snprintf(pl11, sizeof(pl11), "%s/pkgs/planner-1.1.0", fx);
    snprintf(trust, sizeof(trust), "%s/trust", fx);
    if (access(p11, F_OK) != 0) { CHECK(0, "fixture %s", p11); return; }
    uint8_t *tv = NULL;
    size_t tvn = 0;
    if (aip_read_file("models/src/perception-1.1.0/testvec.bin", 1u << 22, &tv, &tvn) != 0 || tvn < 12) {
        CHECK(0, "read the perception test vectors");
        return;
    }
    uint32_t hdr[3];
    memcpy(hdr, tv, sizeof(hdr));
    const float *X = (const float *)(tv + 12);
    char store[200], conf[256], cmd[600];
    snprintf(store, sizeof(store), "/tmp/aip-shadow-test-%d", (int)getpid());
    snprintf(conf, sizeof(conf), "%s.conf", store);
    FILE *f = fopen(conf, "w");
    CHECK(f != NULL, "write %s", conf);
    if (!f) { free(tv); return; }
    fprintf(f, "perception safety shadow_frames=50\nplanner qm\n");
    fclose(f);
    aip_core_config_t cfg = { 0 };
    cfg.store_dir = store;
    cfg.trust_dir = trust;
    cfg.deploy_conf = conf;
    cfg.max_sessions_per_conn = 4;
    cfg.qm = (aip_qm_sched_t){ .workers = 1, .hi_prio = 10, .lo_prio = 2, .budget_us = 20000, .period_us = 100000 };
    aip_core_t *k = aip_core_create(&cfg);
    CHECK(k != NULL, "core with a shadow rule");
    if (!k) { free(tv); return; }
    core = k;                                     /* run_wait() submits to it */
    aip_msg_pkg_t m;
    const char *paths[] = { p10, p11, pl10, pl11 };
    for (int i = 0; i < 4; i++) {
        memset(&m, 0, sizeof(m));
        m.op = AIP_PKG_REGISTER;
        aip_strlcpy(m.path, paths[i], sizeof(m.path));
        CHECK((aip_core_pkg(k, &m)) == (SCOREAI_EOK), "register %s %s", m.out_name, m.out_version);
        char n[AIP_NAME_MAX], v[AIP_VER_MAX];
        aip_strlcpy(n, m.out_name, sizeof(n));
        aip_strlcpy(v, m.out_version, sizeof(v));
        CHECK((pkg_op(k, AIP_PKG_VERIFY, n, v, &m)) == (SCOREAI_EOK), "verify %s %s", n, v);
    }
    CHECK_EQ(pkg_op(k, AIP_PKG_SHADOW, "perception", "1.1.0", &m), SCOREAI_EVERIFY,
             "no shadow without an active version to compare with");
    CHECK_EQ(m.pkg_error, AIP_PKGE_NO_ACTIVE_VERSION, "NO_ACTIVE_VERSION");
    CHECK_EQ(pkg_op(k, AIP_PKG_ACTIVATE, "perception", "1.0.0", &m), SCOREAI_EOK,
             "the first version is activated without a shadow run: there is nothing to compare it with");
    CHECK_EQ(pkg_op(k, AIP_PKG_APPROVE, "perception", "1.0.0", &m), SCOREAI_EOK, "and approved as last-known-good");
    CHECK_EQ(pkg_op(k, AIP_PKG_ACTIVATE, "perception", "1.1.0", &m), SCOREAI_EVERIFY,
             "1.1.0 is refused before it has run in shadow");
    CHECK_EQ(m.pkg_error, AIP_PKGE_SHADOW_PENDING, "SHADOW_PENDING");
    CHECK(strstr(m.detail, "not run in shadow") && strstr(m.detail, "50"), "and the reply says why: %s", m.detail);
    CHECK_EQ(pkg_op(k, AIP_PKG_SHADOW, "perception", "1.0.0", &m), SCOREAI_EVERIFY,
             "the active version cannot shadow itself");
    CHECK((m.pkg_error) == (AIP_PKGE_INVALID_ARGUMENT), "INVALID_ARGUMENT: %s", m.detail);
    CHECK_EQ(pkg_op(k, AIP_PKG_SHADOW, "perception", "9.9.9", &m), SCOREAI_EVERIFY, "an unknown version");
    CHECK_EQ(m.pkg_error, AIP_PKGE_NOT_FOUND, "NOT_FOUND");
    CHECK((pkg_op(k, AIP_PKG_SHADOW, "perception", "1.1.0", &m)) == (SCOREAI_EOK), "1.1.0 shadows 1.0.0: %s", m.detail);
    CHECK(strstr(m.detail, "1.1.0") && strstr(m.detail, "1.0.0") && strstr(m.detail, "never answers"),
          "the reply says what a shadow does: %s", m.detail);

    aip_conn_t *c = NULL;
    {
        aip_client_id_t id = { 400, getuid(), getgid() };
        c = aip_conn_open(k, &id);
    }
    aip_msg_load_t lm;
    memset(&lm, 0, sizeof(lm));
    snprintf(lm.name, sizeof(lm.name), "%s", "perception");
    CHECK_EQ(aip_core_load(k, c, &lm), SCOREAI_EOK, "load perception");
    CHECK(strcmp(lm.version, "1.0.0") == 0, "clients get the active 1.0.0, not the shadow: %s", lm.version);
    uint32_t sent = 0, right = 0;
    for (uint32_t i = 0; i < 80; i++) {
        tjob_t t;
        tjob_init(&t, c, lm.session_id, X + (size_t)(i % hdr[0]) * hdr[1], hdr[1] * 4, 0, 0);
        if (run_wait(&t) == SCOREAI_EOK && t.job.out_len == 16) sent++;
        right += t.job.out_len == 16;
        if (i % 8 == 7) usleep(2000);            /* a 50 Hz loop leaves time between frames */
    }
    CHECK_EQ(sent, 80, "80 requests answered by 1.0.0");
    long n = shadow_frames_seen(k, "perception", &m);
    long agree = report_field(m.detail, "agree"), differ = report_field(m.detail, "differ");
    long dropped = report_field(m.detail, "dropped"), errs = report_field(m.detail, "err");
    CHECK(n + dropped == 80 && n >= 50, "every request reached the shadow or was counted as dropped: %s", m.detail);
    CHECK(agree + differ == n && agree > 0, "each compared frame agrees or differs: %s", m.detail);
    CHECK_EQ(errs, 0, "the shadow ran every frame");
    CHECK_EQ(report_field(m.detail, "k"), 4, "compared class by class (4 scores)");
    CHECK_EQ(report_field(m.detail, "on"), 1, "still watching");
    long rows = 0;
    for (int r = 0; r < 4; r++) {
        pkg_op(k, AIP_PKG_SHADOW, "perception", r == 0 ? "?r0" : r == 1 ? "?r1" : r == 2 ? "?r2" : "?r3", &m);
        long a, b, cc, d;
        CHECK(sscanf(m.detail, "r=%*d %ld %ld %ld %ld", &a, &b, &cc, &d) == 4, "matrix row %d: %s", r, m.detail);
        rows += a + b + cc + d;
    }
    CHECK_EQ(rows, n, "the matrix holds every compared frame (active class by shadow class)");

    CHECK((pkg_op(k, AIP_PKG_ACTIVATE, "perception", "1.1.0", &m)) == (SCOREAI_EOK),
             "after %ld frames in shadow, 1.1.0 may be activated", n);
    pkg_op(k, AIP_PKG_SHADOW, "perception", "?", &m);
    CHECK((report_field(m.detail, "on")) == (0), "activated: it stops watching, its record stays: %s", m.detail);
    CHECK((report_field(m.detail, "n")) == (n), "with its %ld frames", n);
    CHECK_EQ(pkg_op(k, AIP_PKG_ROLLBACK, "perception", "", &m), SCOREAI_EOK, "a rollback is never held back");
    CHECK(strcmp(m.out_version, "1.0.0") == 0, "back to 1.0.0");
    aip_conn_close(k, c);

    /* a QM model: outputs compared byte for byte, frames from the QM workers */
    CHECK_EQ(pkg_op(k, AIP_PKG_ACTIVATE, "planner", "1.0.0", &m), SCOREAI_EOK, "planner 1.0.0 active");
    CHECK_EQ(pkg_op(k, AIP_PKG_SHADOW, "planner", "1.1.0", &m), SCOREAI_EOK, "planner 1.1.0 in shadow");
    {
        aip_client_id_t id = { 401, getuid(), getgid() };
        c = aip_conn_open(k, &id);
    }
    memset(&lm, 0, sizeof(lm));
    snprintf(lm.name, sizeof(lm.name), "%s", "planner");
    CHECK_EQ(aip_core_load(k, c, &lm), SCOREAI_EOK, "load the planner");
    const char *scene = "SCENE pedestrian 18m ego 42kmh wet";
    /* a shadow frame gets its request's deadline window (1 s without one):
     * a generous deadline keeps a sanitizer build, where a plan can take
     * over a second, from timing the shadow out */
    const uint64_t window = 60ull * 1000000000ull;
    for (int i = 0; i < 3; i++) {
        tjob_t t;
        tjob_init(&t, c, lm.session_id, scene, (uint32_t)strlen(scene), aip_now_ns() + window, 0);
        CHECK((run_wait(&t)) == (SCOREAI_EOK), "planner request %d", i);
    }
    n = shadow_frames_seen(k, "planner", &m);
    CHECK((n) == (3), "three planner requests reached the shadow: %s", m.detail);
    CHECK_EQ(report_field(m.detail, "k"), 0, "text outputs are compared byte for byte");
    CHECK_EQ(pkg_op(k, AIP_PKG_SHADOW, "planner", "-", &m), SCOREAI_EOK, "stop the planner's shadow");
    {
        tjob_t t;
        tjob_init(&t, c, lm.session_id, scene, (uint32_t)strlen(scene), aip_now_ns() + window, 0);
        run_wait(&t);
    }
    usleep(50000);
    pkg_op(k, AIP_PKG_SHADOW, "planner", "?", &m);
    CHECK(report_field(m.detail, "on") == 0 && report_field(m.detail, "n") == 3,
          "stopped: no new frames, the record stays: %s", m.detail);
    aip_conn_close(k, c);
    aip_core_destroy(k);
    core = NULL;

    /* without QM workers there is nothing to run a shadow on */
    cfg.qm.workers = 0;
    k = aip_core_create(&cfg);
    CHECK(k != NULL, "core without QM workers");
    if (k) {
        CHECK((pkg_op(k, AIP_PKG_SHADOW, "perception", "1.1.0", &m)) == (SCOREAI_EVERIFY),
                 "a shadow is refused without QM workers: %s", m.detail);
        CHECK(strstr(m.detail, "QM worker") != NULL, "and the reply says why: %s", m.detail);
        aip_core_destroy(k);
    }
    free(tv);
    snprintf(cmd, sizeof(cmd), "rm -rf '%s' '%s'", store, conf);
    CHECK(system(cmd) == 0, "clean up %s", store);
}

int main(int argc, char **argv)
{
    planner_path = argc > 1 ? argv[1] : "models/src/planner-1.0.0/planner.aipl";
    const char *fixtures = argc > 2 ? argv[2] : NULL;    /* tests/make_fixtures.py output */
    char store[256];
    snprintf(store, sizeof(store), "/tmp/aip-core-test-%d", (int)getpid());
    aip_core_config_t cfg = { 0 };
    cfg.store_dir = store;
    cfg.trust_dir = "/nonexistent";
    cfg.dev_mode = 1;
    cfg.max_sessions_per_conn = 4;
    cfg.qm = (aip_qm_sched_t){ .workers = 1, .hi_prio = 10, .lo_prio = 2, .budget_us = 20000, .period_us = 100000 };
    core = aip_core_create(&cfg);
    CHECK(core != NULL, "core");
    test_basic();
    test_quota();
    test_cancel_and_queue();
    test_disconnect_running();
    test_partial();
    test_concurrency();
    test_hello();
    test_domain_of();
    aip_core_destroy(core);
    test_admission(fixtures);
    test_blackbox();
    test_blackbox_long_summary();
    test_blackbox_concurrent();
    test_monitor_unit();
    test_monitor_parser_fuzz();
    test_monitor_core(fixtures);
    test_shadow(fixtures);
    aip_rmtree(store);
    return t_done("test_core");
}
