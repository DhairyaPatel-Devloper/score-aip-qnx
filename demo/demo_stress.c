/*
 * demo_stress.c — Blue-team stress test for the AI Platform service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Hammers the service with rapid operations to find races and leaks.
 * All tests should PASS on a correctly implemented service.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <devctl.h>
#include "scoreai.h"
#include "aip_proto.h"

static int fails;
#define CHECK(c, what) do { if (c) printf("  PASS  %s\n", what); \
    else { printf("  FAIL  %s\n", what); fails++; } } while (0)

static int alive(int fd) {
    aip_msg_status_t st; memset(&st, 0, sizeof(st));
    return devctl(fd, AIP_CMD_STATUS, &st, sizeof(st), NULL) == EOK;
}

int main(void) {
    printf("=== score-aip-qnx: Blue-team Stress Test ===\n\n");

    scoreai_t conn = NULL;
    int rc = scoreai_open(&conn, "/dev/score/aip");
    if (rc != SCOREAI_EOK) {
        fprintf(stderr, "Cannot connect: %s\n", scoreai_strerror(rc));
        return 1;
    }

    int fd = open("/dev/score/aip", O_RDWR);
    if (fd < 0) { perror("open"); return 1; }

    /* --- Test 1: Fill all 16 model slots --- */
    printf("-- 1. Fill all 16 model slots\n");
    scoreai_model_id ids[16];
    int loaded = 0;
    for (int i = 0; i < 16; i++) {
        char name[32], path[32];
        snprintf(name, sizeof(name), "model_%d", i);
        snprintf(path, sizeof(path), "stub:%d", 10 + i);
        scoreai_model_desc_t d = { .path = path, .name = name, .max_batch = 1 };
        rc = scoreai_load(conn, &d, &ids[i]);
        if (rc == SCOREAI_EOK) loaded++;
    }
    CHECK(loaded == 16, "loaded 16 models");

    /* Try loading a 17th — should fail */
    scoreai_model_id extra;
    scoreai_model_desc_t d17 = { .path = "stub:10", .name = "overflow", .max_batch = 1 };
    rc = scoreai_load(conn, &d17, &extra);
    CHECK(rc != SCOREAI_EOK, "17th model rejected (slots full)");

    /* --- Test 2: Unload all and reload --- */
    printf("-- 2. Unload all and reload\n");
    for (int i = 0; i < 16; i++)
        scoreai_unload(conn, ids[i]);

    /* Reload to verify slots are free */
    scoreai_model_desc_t d_reload = { .path = "stub:10", .name = "reloaded", .max_batch = 1 };
    scoreai_model_id rid;
    rc = scoreai_load(conn, &d_reload, &rid);
    CHECK(rc == SCOREAI_EOK, "can reload after unloading all");
    if (rc == SCOREAI_EOK) scoreai_unload(conn, rid);

    /* --- Test 3: Rapid deadline cancellations --- */
    printf("-- 3. Rapid deadline cancellations (10 rounds)\n");
    int cancel_ok = 0;
    for (int i = 0; i < 10; i++) {
        scoreai_model_id mid;
        scoreai_model_desc_t dd = { .path = "stub:500", .name = "rapid", .max_batch = 1 };
        rc = scoreai_load(conn, &dd, &mid);
        if (rc != SCOREAI_EOK) continue;

        scoreai_invoke_t req;
        memset(&req, 0, sizeof(req));
        req.model = mid;
        req.deadline_ns = scoreai_deadline_from_ms(50); /* 50ms deadline on 500ms model */

        scoreai_result_t res;
        scoreai_invoke(conn, &req, &res);
        if (res.status == SCOREAI_ETIMEOUT) cancel_ok++;

        scoreai_unload(conn, mid);
    }
    CHECK(cancel_ok == 10, "all 10 rapid cancellations returned ETIMEOUT");

    /* --- Test 4: Double unload (should fail gracefully) --- */
    printf("-- 4. Double unload\n");
    scoreai_model_desc_t dd4 = { .path = "stub:10", .name = "double", .max_batch = 1 };
    scoreai_model_id mid4;
    scoreai_load(conn, &dd4, &mid4);
    rc = scoreai_unload(conn, mid4);
    CHECK(rc == SCOREAI_EOK, "first unload succeeds");
    rc = scoreai_unload(conn, mid4);
    CHECK(rc != SCOREAI_EOK, "second unload fails (already gone)");

    /* --- Test 5: Cancel a model that is not busy --- */
    printf("-- 5. Cancel non-busy model\n");
    scoreai_model_desc_t dd5 = { .path = "stub:10", .name = "idle", .max_batch = 1 };
    scoreai_model_id mid5;
    scoreai_load(conn, &dd5, &mid5);

    aip_msg_cancel_t cm; memset(&cm, 0, sizeof(cm));
    cm.model_id = mid5;
    devctl(fd, AIP_CMD_CANCEL, &cm, sizeof(cm), NULL);
    /* Should not crash */
    CHECK(alive(fd), "service alive after cancel-when-idle");
    scoreai_unload(conn, mid5);

    /* --- Test 6: STATUS counters --- */
    printf("-- 6. STATUS counters\n");
    aip_msg_status_t st; memset(&st, 0, sizeof(st));
    devctl(fd, AIP_CMD_STATUS, &st, sizeof(st), NULL);
    CHECK(st.total_invokes > 0, "total_invokes > 0");
    CHECK(st.total_timeouts > 0, "total_timeouts > 0 (from rapid cancels)");

    /* --- Test 7: Invoke with deadline=1 (already expired) --- */
    printf("-- 7. Already-expired deadline\n");
    scoreai_model_desc_t dd7 = { .path = "stub:100", .name = "expired", .max_batch = 1 };
    scoreai_model_id mid7;
    scoreai_load(conn, &dd7, &mid7);
    scoreai_invoke_t req7;
    memset(&req7, 0, sizeof(req7));
    req7.model = mid7;
    req7.deadline_ns = 1; /* nanosecond 1 — long expired */
    scoreai_result_t res7;
    scoreai_invoke(conn, &req7, &res7);
    CHECK(res7.status == SCOREAI_ETIMEOUT, "expired deadline returns ETIMEOUT immediately");
    scoreai_unload(conn, mid7);

    /* --- Final --- */
    /* Clean up any remaining models */
    for (uint32_t mid = 0; mid < 100; mid++) {
        aip_msg_unload_t u; memset(&u, 0, sizeof(u)); u.model_id = mid;
        devctl(fd, AIP_CMD_UNLOAD, &u, sizeof(u), NULL);
    }
    CHECK(alive(fd), "service alive at end");
    close(fd);

    printf("\n%s (%d failure%s)\n",
           fails ? "RESULT: FAIL" : "RESULT: ALL PASS",
           fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
