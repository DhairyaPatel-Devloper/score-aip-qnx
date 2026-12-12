/*
 * demo_secpol.c — Access control demo (run as root)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The same request is made twice: once as root, once after dropping to an
 * unprivileged user. The service decides from the identity the kernel
 * reports, so the second one is refused. This shows the default behaviour
 * with no security policy loaded.
 *
 * Exit code 0 = root allowed and the unprivileged caller denied.
 */

#include <stdio.h>
#include <unistd.h>
#include <sys/wait.h>
#include "scoreai.h"

#define UNPRIVILEGED_ID  1000

static int try_load(void) {
    scoreai_t conn;
    scoreai_model_id id;
    scoreai_model_desc_t desc = { .path = "stub:100", .name = "secpol-probe" };

    int rc = scoreai_open(&conn, "/dev/score/aip");
    if (rc != SCOREAI_EOK)
        return rc;
    rc = scoreai_load(conn, &desc, &id);
    if (rc == SCOREAI_EOK)
        scoreai_unload(conn, id);
    scoreai_close(conn);
    return rc;
}

int main(void) {
    printf("=== score-aip-qnx: Access Control Demo ===\n\n");

    if (getuid() != 0) {
        fprintf(stderr, "Run this demo as root.\n");
        return 1;
    }

    int as_root = try_load();
    printf("  load as root:              %s\n", scoreai_strerror(as_root));
    fflush(stdout);

    pid_t pid = fork();
    if (pid == 0) {
        if (setgid(UNPRIVILEGED_ID) != 0 || setuid(UNPRIVILEGED_ID) != 0)
            _exit(2);
        int rc = try_load();
        printf("  load as uid %d:          %s\n", UNPRIVILEGED_ID,
               scoreai_strerror(rc));
        fflush(stdout);
        _exit(rc == SCOREAI_EDENIED ? 0 : 1);
    }

    int st = 0;
    int denied = pid > 0 && waitpid(pid, &st, 0) == pid &&
                 WIFEXITED(st) && WEXITSTATUS(st) == 0;
    int ok = as_root == SCOREAI_EOK && denied;

    printf("\nRESULT: %s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
