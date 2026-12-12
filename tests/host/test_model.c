/*
 * test_model.c — host tests for the portable core (model manager + stub
 * backend). Runs on the build machine under sanitizers: make test-host
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

#include "aip_model.h"
#include "scoreai.h"

static int fails;
#define CHECK(c, what) do { if (c) printf("  PASS  %s\n", what); \
    else { printf("  FAIL  %s (line %d)\n", what, __LINE__); fails++; } } while (0)

static uint64_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static uint32_t load(aip_model_mgr_t *m, const char *path, int pid,
                     const void *conn) {
    uint32_t id = 0;
    if (aip_model_load(m, path, "t", 1, pid, conn, &id) != SCOREAI_EOK)
        return 0;
    return id;
}

static int run(aip_model_mgr_t *m, uint32_t id, aip_rcvid_t rcvid, int pid,
               uint64_t deadline_ms, aip_aborted_fn aborted) {
    char out[256];
    size_t n = 0;
    uint64_t dl = deadline_ms ? (now_ms() + deadline_ms) * 1000000ULL : 0;
    return aip_model_invoke(m, id, rcvid, pid, dl, aborted,
                            "x", 1, out, sizeof(out), &n);
}

typedef struct {
    aip_model_mgr_t *m;
    uint32_t id;
    aip_rcvid_t rcvid;
    int pid, rc;
    pthread_t tid;
} job_t;

static void *job_main(void *arg) {
    job_t *j = arg;
    j->rc = run(j->m, j->id, j->rcvid, j->pid, 0, NULL);
    return NULL;
}

static void start(job_t *j) {
    uint32_t loaded, active, before;
    aip_model_counts(j->m, &loaded, &before);
    pthread_create(&j->tid, NULL, job_main, j);
    do {                                    /* wait until it is running */
        usleep(1000);
        aip_model_counts(j->m, &loaded, &active);
    } while (active == before);
}

static int gave_up(aip_rcvid_t rcvid) { (void)rcvid; return 1; }

int main(void) {
    aip_model_mgr_t *m = aip_model_mgr_create("stub", 16);
    int ca, cb;                             /* stand-ins for connections */
    uint32_t loaded, active;
    if (!m) return 1;

    uint32_t fast = load(m, "stub:10", 100, &ca);
    uint32_t slow = load(m, "stub:5000", 100, &ca);
    CHECK(fast && slow, "load");
    CHECK(run(m, fast, 1, 100, 0, NULL) == SCOREAI_EOK, "invoke");
    CHECK(run(m, fast, 1, 200, 0, NULL) == SCOREAI_EDENIED,
          "another process cannot invoke");
    CHECK(aip_model_unload(m, fast, 200) == SCOREAI_EDENIED,
          "another process cannot unload");

    char out[256];
    size_t n = 0;
    int rc = aip_model_invoke(m, fast, 1, 100, 0, NULL, "\x01\x02\x03", 3,
                              out, sizeof(out), &n);
    CHECK(rc == SCOREAI_EOK && n == strlen(out) + 1 &&
          strstr(out, "\"input_bytes\": 3, \"input_sum\": 6"),
          "the backend reads the input and writes the output");
    rc = aip_model_invoke(m, fast, 1, 100, 0, NULL, "x", 1, out, 8, &n);
    CHECK(rc == SCOREAI_EBACKEND && n == 0,
          "a too-small output buffer is an error, not a truncated result");

    uint64_t t0 = now_ms();
    CHECK(run(m, slow, 2, 100, 0, gave_up) == SCOREAI_ECANCEL &&
          now_ms() - t0 < 1000,
          "a client that gave up before the job was visible is cancelled");

    t0 = now_ms();
    CHECK(run(m, slow, 3, 100, 50, NULL) == SCOREAI_ETIMEOUT &&
          now_ms() - t0 < 1000,
          "the deadline is enforced without any cancel request");

    job_t j = { .m = m, .id = slow, .rcvid = 4, .pid = 100 };
    start(&j);
    CHECK(run(m, slow, 5, 100, 0, NULL) == SCOREAI_EBUSY, "model busy");
    CHECK(aip_model_unload(m, slow, 100) == SCOREAI_EBUSY,
          "a running model cannot be unloaded");
    CHECK(aip_model_cancel_by_rcvid(m, 999) == 0, "unknown rcvid is ignored");
    CHECK(aip_model_cancel_by_rcvid(m, 4) == 1, "cancel by rcvid");
    pthread_join(j.tid, NULL);
    CHECK(j.rc == SCOREAI_ECANCEL, "cancelled job reports ECANCEL");

    j.rcvid = ((int64_t)1 << 32) | 4;
    start(&j);
    CHECK(aip_model_cancel_by_rcvid(m, 4) == 0,
          "receive IDs that differ only above bit 31 are not confused");
    CHECK(aip_model_cancel_by_rcvid(m, j.rcvid) == 1, "cancel by 64-bit rcvid");
    pthread_join(j.tid, NULL);

    start(&j);
    aip_model_release_conn(m, &ca);
    pthread_join(j.tid, NULL);
    aip_model_counts(m, &loaded, &active);
    CHECK(j.rc == SCOREAI_ECANCEL && loaded == 0 && active == 0,
          "closing a connection stops its job and releases its models");

    int ok = 1;
    for (int i = 0; i < AIP_MAX_MODELS_PER_PID; i++)
        ok &= load(m, "stub:10", 100, &ca) != 0;
    CHECK(ok && load(m, "stub:10", 100, &ca) == 0, "per-process model limit");
    CHECK(load(m, "stub:10", 200, &cb) != 0, "other processes can still load");
    aip_model_release_conn(m, &ca);
    aip_model_release_conn(m, &cb);

    job_t jobs[AIP_MAX_ACTIVE_INVOKES];
    for (int i = 0; i < AIP_MAX_ACTIVE_INVOKES; i++) {
        jobs[i] = (job_t){ .m = m, .id = load(m, "stub:5000", 300, &cb),
                           .rcvid = 10 + i, .pid = 300 };
        start(&jobs[i]);
    }
    uint32_t extra = load(m, "stub:10", 300, &cb);
    CHECK(run(m, extra, 50, 300, 0, NULL) == SCOREAI_EBUSY,
          "invokes are capped below the thread pool size");
    for (int i = 0; i < AIP_MAX_ACTIVE_INVOKES; i++) {
        aip_model_cancel(m, jobs[i].id, 300);
        pthread_join(jobs[i].tid, NULL);
    }

    aip_model_mgr_destroy(m);
    printf("\n%s (%d failure%s)\n", fails ? "RESULT: FAIL" : "RESULT: PASS",
           fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
