/*
 * demo_safety_gate.c - only clients the system trusts may use the safety lane
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The perception model is deployed in the safety domain: it runs inline at
 * its caller's priority and has a fixed number of sessions. If any app could
 * open it, an infotainment app could take its sessions or hold its runtime
 * while the brake loop waits: interference from QM software into the safety
 * path. So opening a safety-domain session needs more than the load
 * permission.
 *
 * QNX: the service creates the custom ability "scoreai/safety" at start-up
 * (procmgr_ability_create()) and checks each safety load with
 * ConnectClientInfoAble(), which reads what the kernel keeps for the sending
 * process. Root holds it by default; a security policy grants it to others.
 * Here a child process plays the infotainment app: it denies itself the
 * ability and locks it, the way a launcher would before starting an app,
 * then tries to open perception (refused), opens the planner (allowed) and
 * tries to take the ability back (it cannot), and is refused again.
 *
 * Linux: the same check uses a group (start the service with
 * SECPOL_scoreai_safety_GID=<gid>). As root the demo also shows a client in
 * that group being let in.
 *
 *   demo_safety_gate [-T tag]
 */
#include "demo_common.h"

#include <errno.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __QNX__
#include <sys/procmgr.h>
#endif

enum { B_SAFETY = 1, B_QM = 2, B_RETAKE = 4, B_SAFETY_AGAIN = 8, B_SETUP = 64 };

/* What a client gets: bit B_SAFETY if perception opened, B_QM if the
 * planner (or a QM stand-in in developer mode) opened. */
static int try_models(const char *who, int *rc_safety)
{
    scoreai_t c;
    if (scoreai_open(&c, getenv("SCOREAI_PATH")) != SCOREAI_EOK) return -1;
    int bits = 0, pe = 0;
    scoreai_session_t s;
    int rc = scoreai_load(c, "perception", "^1.0.0", &s, NULL, &pe);
    if (rc_safety) *rc_safety = rc;
    if (rc == SCOREAI_EOK) bits |= B_SAFETY;
    printf("  %-28s perception (safety): %s\n", who, rc == SCOREAI_EOK ? "opened" : scoreai_strerror(rc));
    rc = demo_load(c, "planner", "aip-stub", "stub:200", SCOREAI_DOMAIN_QM, &s, NULL);
    if (rc == SCOREAI_EOK) bits |= B_QM;
    printf("  %-28s planner (QM):        %s\n", who, rc == SCOREAI_EOK ? "opened" : scoreai_strerror(rc));
    scoreai_close(c);
    return bits;
}

/* The infotainment app, in a child process. */
static int infotainment(void)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        int bits = 0;
#ifdef __QNX__
        int id = procmgr_ability_lookup("scoreai/safety");
        if (id < 0) _exit(B_SETUP);
        /* deny and lock it for root and non-root: what a launcher does
         * before it starts an app that was never granted the safety lane */
        if (procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY |
                                   PROCMGR_AOP_LOCK | (unsigned)id, PROCMGR_AID_EOL) != EOK)
            _exit(B_SETUP);
        bits = try_models("infotainment (no ability)", NULL);
        if (bits < 0) _exit(B_SETUP);
        /* try to take it back */
        int back = procmgr_ability(0, PROCMGR_ADN_ROOT | PROCMGR_AOP_ALLOW | (unsigned)id, PROCMGR_AID_EOL);
        printf("  %-28s takes the ability back:  %s\n", "infotainment (no ability)",
               back == EOK ? "call returned EOK (locked, so nothing changed)" : strerror(back));
        bits |= B_RETAKE;
        int again = try_models("infotainment (after retry)", NULL);
        if (again > 0 && (again & B_SAFETY)) bits |= B_SAFETY_AGAIN;
#else
        /* Linux: this process's group is not the safety group */
        bits = try_models("infotainment (other group)", NULL);
        if (bits < 0) _exit(B_SETUP);
#endif
        fflush(stdout);
        _exit(bits);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

#ifndef __QNX__
/* Linux, as root: a client in the safety group (the brake controller). */
static int brake_in_group(gid_t g)
{
    fflush(stdout);
    pid_t pid = fork();
    if (pid == 0) {
        if (setgid(g) != 0) _exit(B_SETUP);
        int bits = try_models("brake controller (group)", NULL);
        fflush(stdout);
        _exit(bits < 0 ? B_SETUP : bits);
    }
    int st = 0;
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}
#endif

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);       /* children must not inherit unwritten output */
    const char *tag = "safety_gate";
    int opt;
    while ((opt = getopt(argc, argv, "T:")) != -1) {
        if (opt == 'T') tag = optarg;
        else { fprintf(stderr, "usage: demo_safety_gate [-T tag]\n"); return 2; }
    }
    scoreai_t c = demo_open();
    scoreai_status_t st;
    if (scoreai_status(c, &st) != SCOREAI_EOK) { fprintf(stderr, "status failed\n"); return 2; }
    scoreai_close(c);
    printf("safety lane on %s: %s\n", st.os, st.safety_gate);

#ifdef __QNX__
    if (strncmp(st.safety_gate, "ability", 7) != 0) {
        printf("the service runs without the safety ability; skipped\n");
        return 0;
    }
    int rc_brake = 0;
    int brake = try_models("brake controller (root)", &rc_brake);
    if (brake >= 0 && !(brake & B_SAFETY) && rc_brake != SCOREAI_EDENIED) {
        printf("perception is not installed; skipped\n");
        return 0;
    }
    int info = infotainment();
    printf("RESULT tag=%s os=%s demo=safety_gate brake_safety=%d info_safety=%d info_qm=%d "
           "retake_safety=%d\n", tag, st.os, brake > 0 && (brake & B_SAFETY), info > 0 && (info & B_SAFETY),
           info > 0 && (info & B_QM), info > 0 && (info & B_SAFETY_AGAIN));
    DEMO_EXPECT(brake > 0 && (brake & B_SAFETY), "a client holding scoreai/safety opens the safety model");
    DEMO_EXPECT(info >= 0 && !(info & B_SETUP), "the child could drop its ability");
    DEMO_EXPECT(info > 0 && !(info & B_SAFETY), "without the ability the safety model is refused");
    DEMO_EXPECT(info > 0 && (info & B_QM), "the same client still opens the QM planner");
    DEMO_EXPECT(info > 0 && (info & B_RETAKE) && !(info & B_SAFETY_AGAIN),
                "a locked ability cannot be taken back: still refused");
#else
    const char *g = getenv("SECPOL_scoreai_safety_GID");
    if (strncmp(st.safety_gate, "group", 5) != 0) {
        printf("start the service with SECPOL_scoreai_safety_GID=<gid> for this demo; skipped\n");
        return 0;
    }
    int info = infotainment();
    if (info > 0 && !(info & B_SAFETY) && !(info & B_QM)) {
        printf("no package could be opened at all; skipped\n");
        return 0;
    }
    int brake = -2;
    gid_t sg = 0;
    if (sscanf(st.safety_gate, "group %u", &sg) == 1 && geteuid() == 0) brake = brake_in_group(sg);
    else printf("  (not root: the client in the safety group is not shown)\n");
    (void)g;
    printf("RESULT tag=%s os=%s demo=safety_gate brake_safety=%d info_safety=%d info_qm=%d\n", tag, st.os,
           brake > 0 && (brake & B_SAFETY), info > 0 && (info & B_SAFETY), info > 0 && (info & B_QM));
    DEMO_EXPECT(info > 0 && !(info & B_SAFETY), "a client outside the safety group cannot open the safety model");
    DEMO_EXPECT(info > 0 && (info & B_QM), "the same client still opens the QM planner");
    if (brake != -2)
        DEMO_EXPECT(brake > 0 && (brake & B_SAFETY), "a client in the safety group opens the safety model");
#endif
    return demo_done("demo_safety_gate");
}
