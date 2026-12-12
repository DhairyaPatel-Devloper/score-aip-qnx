/*
 * main.c — score-aip-qnx resource manager entry point
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Registers /dev/score/aip and dispatches client requests.
 * QNX features used:
 *   - Resource manager framework (dispatch, resmgr)
 *   - Priority inheritance on message receipt (default)
 *   - _NTO_CHF_UNBLOCK for deadline cancellation
 *   - secpol_check_permission() for access control
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/resmgr.h>
#include <sys/neutrino.h>
#include <signal.h>

#include "aip_resmgr.h"
#include "aip_model.h"
#include "aip_secpol.h"

#define AIP_DEVICE_PATH  "/dev/score/aip"
#define AIP_MAX_MODELS   16

static volatile int g_running = 1;

static void sig_handler(int sig) {
    (void)sig;
    g_running = 0;
}

static void usage(const char *prog) {
    fprintf(stderr,
        "Usage: %s [options]\n"
        "  -b <backend>  Backend: stub|onnxruntime (default: stub)\n"
        "  -v            Verbose logging\n"
        "  -h            This help\n",
        prog);
}

int main(int argc, char **argv) {
    dispatch_t          *dpp;
    resmgr_attr_t        rattr;
    dispatch_context_t  *ctp;
    int                  opt;
    const char          *backend_name = "stub";
    int                  verbose = 0;

    while ((opt = getopt(argc, argv, "b:vh")) != -1) {
        switch (opt) {
        case 'b': backend_name = optarg; break;
        case 'v': verbose = 1; break;
        default:  usage(argv[0]); return EXIT_FAILURE;
        }
    }

    /* Handle SIGTERM/SIGINT for clean shutdown */
    signal(SIGTERM, sig_handler);
    signal(SIGINT,  sig_handler);

    if (verbose)
        fprintf(stderr, "score-aip: starting with backend=%s\n", backend_name);

    /* Allocate dispatch handle */
    dpp = dispatch_create();
    if (!dpp) {
        perror("dispatch_create");
        return EXIT_FAILURE;
    }

    /* Initialize the resource manager attributes */
    memset(&rattr, 0, sizeof(rattr));
    rattr.nparts_max   = 4;
    rattr.msg_max_size = 4096;

    /* Initialize the AIP context (models, backend, secpol) */
    aip_context_t *ctx = aip_context_create(backend_name, AIP_MAX_MODELS, verbose);
    if (!ctx) {
        fprintf(stderr, "score-aip: failed to create context\n");
        return EXIT_FAILURE;
    }

    /* Register the resource manager at /dev/score/aip
     * Channel flags:
     *   _NTO_CHF_UNBLOCK — allows TimerTimeout-based deadline cancellation
     *   Priority inheritance is ON by default (no _NTO_CHF_FIXED_PRIORITY)
     */
    if (aip_resmgr_attach(dpp, &rattr, AIP_DEVICE_PATH, ctx) != 0) {
        fprintf(stderr, "score-aip: failed to attach %s\n", AIP_DEVICE_PATH);
        aip_context_destroy(ctx);
        return EXIT_FAILURE;
    }

    fprintf(stderr, "score-aip: listening on %s (backend=%s)\n",
            AIP_DEVICE_PATH, backend_name);

    /* Dispatch loop — blocks on MsgReceive, inherits caller's priority */
    ctp = dispatch_context_alloc(dpp);
    if (!ctp) {
        perror("dispatch_context_alloc");
        aip_context_destroy(ctx);
        return EXIT_FAILURE;
    }

    while (g_running) {
        ctp = dispatch_block(ctp);
        if (!ctp) {
            if (errno == EINTR) continue;
            perror("dispatch_block");
            break;
        }
        dispatch_handler(ctp);
    }

    fprintf(stderr, "score-aip: shutting down\n");
    aip_context_destroy(ctx);

    return EXIT_SUCCESS;
}
