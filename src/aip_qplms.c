/*
 * aip_qplms.c — QNX Process Lifecycle Management Service integration
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * QPLMS monitors critical processes and restarts them if they crash.
 * This module registers score-aip with QPLMS so the AI Platform
 * service is automatically restarted on failure — a key requirement
 * for automotive and safety-critical deployments.
 *
 * The integration is optional: if QPLMS is not running (common in
 * dev/QEMU), the service operates normally without it.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dlfcn.h>

#include "aip_qplms.h"

/* QPLMS API types (from qplms/qplms.h when available) */
typedef void *qplms_handle_t;
typedef int (*qplms_register_fn)(const char *name, int flags);
typedef int (*qplms_heartbeat_fn)(void);
typedef int (*qplms_unregister_fn)(void);

static int              qplms_tried = 0;
static qplms_register_fn   fn_register   = NULL;
static qplms_heartbeat_fn  fn_heartbeat  = NULL;
static qplms_unregister_fn fn_unregister = NULL;
static int              qplms_active = 0;

static void qplms_init(void) {
    if (qplms_tried) return;
    qplms_tried = 1;

    void *lib = dlopen("libqplms.so", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) {
        /* QPLMS not available — this is normal in dev/QEMU */
        return;
    }

    fn_register   = (qplms_register_fn)dlsym(lib, "qplms_register");
    fn_heartbeat  = (qplms_heartbeat_fn)dlsym(lib, "qplms_heartbeat");
    fn_unregister = (qplms_unregister_fn)dlsym(lib, "qplms_unregister");
    /* Don't dlclose — keep the library mapped */
}

int aip_qplms_register(const char *service_name, int verbose) {
    qplms_init();

    if (!fn_register) {
        if (verbose)
            fprintf(stderr, "score-aip: QPLMS not available (OK for dev/QEMU)\n");
        return 0;  /* Not an error — QPLMS is optional */
    }

    int rc = fn_register(service_name, 0);
    if (rc == 0) {
        qplms_active = 1;
        if (verbose)
            fprintf(stderr, "score-aip: registered with QPLMS as '%s'\n",
                    service_name);
    } else {
        if (verbose)
            fprintf(stderr, "score-aip: QPLMS registration failed (rc=%d)\n", rc);
    }
    return rc;
}

int aip_qplms_heartbeat(void) {
    if (!qplms_active || !fn_heartbeat)
        return 0;
    return fn_heartbeat();
}

void aip_qplms_unregister(void) {
    if (!qplms_active || !fn_unregister)
        return;
    fn_unregister();
    qplms_active = 0;
}

int aip_qplms_is_active(void) {
    return qplms_active;
}
