/*
 * demo_secpol.c - least privilege per operation
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The service checks every call against a permission of the custom secpol
 * class "scoreai" (load, invoke, lifecycle, admin). With no security policy
 * loaded, QNX's documented fallback applies: the server's environment
 * variables SECPOL_scoreai_<perm>_GID name the group a client must have.
 * Start the service for this demo like this (scripts/run_demos.sh does):
 *
 *   SECPOL_scoreai_load_GID=2000 SECPOL_scoreai_invoke_GID=2000 \
 *   SECPOL_scoreai_lifecycle_GID=3000 SECPOL_scoreai_admin_GID=3000 score-aip ...
 *
 * The demo must run as root: it forks children that drop to these groups.
 */
#include "demo_common.h"

#include <grp.h>
#include <sys/wait.h>
#ifdef __QNX__
#include <sys/procmgr.h>
#endif

typedef struct { const char *who; gid_t gid; uid_t uid; int load, invoke, lifecycle; } role_t;

static int as_role(const role_t *r)
{
    pid_t pid = fork();
    if (pid == 0) {
        gid_t g = r->gid;
#ifdef __QNX__
        /* Perception is a safety-domain model, so opening it also needs the
         * scoreai/safety ability, which non-root processes lack by default.
         * A role that may load keeps it across the drop to a normal user:
         * the documented way, procmgr_ability() before setuid(). */
        if (r->load) {
            int id = procmgr_ability_lookup("scoreai/safety");
            if (id >= 0)
                procmgr_ability(0, PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | (unsigned)id, PROCMGR_AID_EOL);
        }
#endif
        if (setgroups(1, &g) != 0 || setgid(r->gid) != 0 || setuid(r->uid) != 0) _exit(90);
        scoreai_t c;
        if (scoreai_open(&c, getenv("SCOREAI_PATH")) != SCOREAI_EOK) _exit(91);
        int bits = 0, pe = 0;
        scoreai_session_t s;
        if (scoreai_load(c, "perception", "^1.0.0", &s, NULL, &pe) == SCOREAI_EOK) {
            bits |= 1;
            float in[65], out[4];
            demo_scan(in, 10.0, 20.0);
            scoreai_request_t rq = { .input = in, .input_size = sizeof(in), .output = out, .output_capacity = sizeof(out) };
            scoreai_result_t res;
            if (scoreai_invoke(c, s, &rq, &res) == SCOREAI_EOK) bits |= 2;
        }
        int rc = scoreai_pkg_verify(c, "perception", "1.0.0", &pe);
        if (rc == SCOREAI_EOK) bits |= 4;
        scoreai_close(c);
        _exit(bits);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

int main(void)
{
    if (geteuid() != 0) {
        printf("demo_secpol: needs root to switch user and group; skipped\n");
        return 0;
    }
    if (demo_require_model("demo_secpol", "perception", "perception-1.0.0")) return 2;
    printf("permission checks per operation (perception package must be installed)\n");
    printf("  %-34s %-6s %-6s %-9s\n", "client", "load", "invoke", "lifecycle");
    role_t roles[] = {
        { "app (gid 2000: load, invoke)", 2000, 1000, 1, 1, 0 },
        { "OTA client (gid 3000: lifecycle)", 3000, 1001, 0, 0, 1 },
        { "untrusted (gid 4000: nothing)", 4000, 1002, 0, 0, 0 },
    };
    for (size_t i = 0; i < sizeof(roles) / sizeof(roles[0]); i++) {
        int b = as_role(&roles[i]);
        if (b < 0 || b >= 90) {
            DEMO_EXPECT(0, "%s: child failed (%d)", roles[i].who, b);
            continue;
        }
        int load = b & 1, inv = (b >> 1) & 1, lc = (b >> 2) & 1;
        printf("  %-34s %-6s %-6s %-9s\n", roles[i].who, load ? "yes" : "denied", inv ? "yes" : "denied",
               lc ? "yes" : "denied");
        DEMO_EXPECT(load == roles[i].load && inv == roles[i].invoke && lc == roles[i].lifecycle,
                    "%s gets exactly its permissions", roles[i].who);
    }
    scoreai_t c = demo_open();
    scoreai_status_t st;
    scoreai_status(c, &st);
    DEMO_EXPECT(st.denials > 0, "service counted %llu denials", (unsigned long long)st.denials);
    scoreai_close(c);
    return demo_done("demo_secpol");
}
