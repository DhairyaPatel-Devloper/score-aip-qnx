/*
 * demo_deadline.c — Deadline enforcement demo
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Demonstrates the core value proposition:
 *   1. Load two models: "perception" (fast, 50ms) and "llm" (slow, 2000ms)
 *   2. Run both with a 200ms deadline
 *   3. Perception completes; LLM is cancelled at the deadline
 *   4. The urgent model ALWAYS meets its deadline, regardless of load
 *
 * This is the demo for the hackathon video.
 * Exit code 0 = every call ended the way described above.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scoreai.h"

static void print_result(const char *label, scoreai_result_t *res) {
    printf("  %-12s  status=%-18s  latency=%6llu us  output=%zu bytes\n",
           label,
           scoreai_strerror(res->status),
           (unsigned long long)(res->latency_ns / 1000),
           res->output_size);
}

static int fails;

static void expect(scoreai_result_t *res, int want) {
    if (res->status != want) {
        printf("  FAIL: expected %s\n", scoreai_strerror(want));
        fails++;
    }
}

int main(void) {
    scoreai_t conn;
    int rc;

    printf("=== score-aip-qnx: Deadline Enforcement Demo ===\n\n");

    /* Connect to the service */
    rc = scoreai_open(&conn, "/dev/score/aip");
    if (rc != SCOREAI_EOK) {
        fprintf(stderr, "Failed to connect: %s\n", scoreai_strerror(rc));
        return 1;
    }

    /* Load two models with different inference times */
    scoreai_model_id fast_id, slow_id;

    scoreai_model_desc_t fast_desc = {
        .path = "stub:50",    /* 50ms inference */
        .name = "perception",
    };
    scoreai_model_desc_t slow_desc = {
        .path = "stub:2000",  /* 2000ms inference */
        .name = "llm-planner",
    };

    rc = scoreai_load(conn, &fast_desc, &fast_id);
    printf("Loaded %-14s -> model_id=%u (%s)\n",
           fast_desc.name, fast_id, scoreai_strerror(rc));

    rc = scoreai_load(conn, &slow_desc, &slow_id);
    printf("Loaded %-14s -> model_id=%u (%s)\n\n",
           slow_desc.name, slow_id, scoreai_strerror(rc));

    /* ── Test 1: Both models, 200ms deadline ─────────────────── */
    printf("--- Test 1: Both models, 200ms deadline ---\n");
    printf("  Perception (50ms) should PASS.\n");
    printf("  LLM (2000ms) should be CANCELLED at deadline.\n\n");

    scoreai_invoke_t  req;
    scoreai_result_t  res;

    /* Zero-copy buffers, shared with the service and reused per call. */
    scoreai_buf_t in, out;
    if (scoreai_buf_alloc(conn, 4096, &in) != SCOREAI_EOK ||
        scoreai_buf_alloc(conn, 4096, &out) != SCOREAI_EOK) {
        fprintf(stderr, "Failed to allocate buffers\n");
        return 1;
    }
    memset(in.base, 0x5a, in.size);

    /* Fast model — well within deadline */
    memset(&req, 0, sizeof(req));
    req.input = in;
    req.output = out;
    memset(&res, 0, sizeof(res));
    req.model       = fast_id;
    req.deadline_ns = scoreai_deadline_from_ms(200);
    scoreai_invoke(conn, &req, &res);
    print_result("perception:", &res);
    expect(&res, SCOREAI_EOK);

    /* Slow model — exceeds deadline */
    memset(&req, 0, sizeof(req));
    req.input = in;
    req.output = out;
    memset(&res, 0, sizeof(res));
    req.model       = slow_id;
    req.deadline_ns = scoreai_deadline_from_ms(200);
    scoreai_invoke(conn, &req, &res);
    print_result("llm-planner:", &res);
    expect(&res, SCOREAI_ETIMEOUT);

    /* ── Test 2: No deadline — both complete ─────────────────── */
    printf("\n--- Test 2: Same models, NO deadline ---\n");
    printf("  Both should complete (LLM takes ~2s).\n\n");

    memset(&req, 0, sizeof(req));
    req.input = in;
    req.output = out;
    memset(&res, 0, sizeof(res));
    req.model = fast_id;
    scoreai_invoke(conn, &req, &res);
    print_result("perception:", &res);
    expect(&res, SCOREAI_EOK);

    memset(&req, 0, sizeof(req));
    req.input = in;
    req.output = out;
    memset(&res, 0, sizeof(res));
    req.model = slow_id;
    scoreai_invoke(conn, &req, &res);
    print_result("llm-planner:", &res);
    expect(&res, SCOREAI_EOK);

    /* ── Test 3: Show priority inheritance ────────────────────── */
    printf("\n--- Test 3: Priority inheritance ---\n");
    printf("  The service thread runs at OUR priority.\n");
    printf("  An urgent caller preempts a slow one.\n");
    printf("  (Full demo needs two concurrent callers — see demo_priority.c)\n\n");

    /* Cleanup */
    scoreai_unload(conn, fast_id);
    scoreai_unload(conn, slow_id);
    scoreai_buf_free(conn, &in);
    scoreai_buf_free(conn, &out);
    scoreai_close(conn);

    printf("=== Demo complete: %s ===\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
