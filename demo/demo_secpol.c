/*
 * demo_secpol.c — Security policy demo
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Shows that an unauthorized process cannot use the AI Platform.
 * When secpol is configured, only processes with the "scoreai/invoke"
 * permission can call the service.
 */

#include <stdio.h>
#include "scoreai.h"

int main(void) {
    scoreai_t conn;

    printf("=== score-aip-qnx: Security Policy Demo ===\n\n");

    int rc = scoreai_open(&conn, "/dev/score/aip");
    if (rc != SCOREAI_EOK) {
        fprintf(stderr, "Cannot connect: %s\n", scoreai_strerror(rc));
        return 1;
    }

    /* Try to load a model — will be denied if secpol blocks us */
    scoreai_model_id id;
    scoreai_model_desc_t desc = {
        .path = "stub:100",
        .name = "unauthorized-model",
    };

    rc = scoreai_load(conn, &desc, &id);
    if (rc == SCOREAI_EDENIED) {
        printf("PASS: Access denied by security policy (as expected).\n");
        printf("  Our process type_id is not in the scoreai/invoke allow list.\n");
    } else if (rc == SCOREAI_EOK) {
        printf("INFO: Access granted (no secpol configured — dev/QEMU mode).\n");
        printf("  In production, configure secpol to restrict access.\n");
        scoreai_unload(conn, id);
    } else {
        printf("ERROR: unexpected result: %s\n", scoreai_strerror(rc));
    }

    scoreai_close(conn);
    return 0;
}
