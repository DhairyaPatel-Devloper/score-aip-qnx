/*
 * demo_lifecycle.c - the S-CORE AI Model Package lifecycle, end to end
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Implements the calls drafted in eclipse-score/ai_platform#2 / PR #19:
 * register, verify, activate, rollback (plus approve for last-known-good),
 * and Load resolving only to the active verified version.
 *
 *   demo_lifecycle [packages_dir]    (default $SCOREAI_PKGS or models/packages)
 */
#include "demo_common.h"

static char dir[512];

static const char *pkg(const char *rel)
{
    static char p[2][768];
    static int i;
    i ^= 1;
    snprintf(p[i], sizeof(p[i]), "%s/%s", dir, rel);
    return p[i];
}

static void step(const char *what, int rc, int pe, int want_rc, int want_pe)
{
    static int hinted;
    const char *got = rc == SCOREAI_EVERIFY ? scoreai_pkg_strerror(pe) : scoreai_strerror(rc);
    const char *want = want_rc == SCOREAI_EVERIFY ? scoreai_pkg_strerror(want_pe) : scoreai_strerror(want_rc);
    DEMO_EXPECT(rc == want_rc && (rc != SCOREAI_EVERIFY || pe == want_pe), "%-46s -> %s%s%s%s", what,
                got, rc == want_rc ? "" : "   (expected ", rc == want_rc ? "" : want, rc == want_rc ? "" : ")");
    if (rc == SCOREAI_EVERIFY && pe == SCOREAI_PKG_SIGNATURE_INVALID && want_rc == SCOREAI_EOK && !hinted) {
        hinted = 1;   /* every step after this one fails for the same reason */
        printf("  hint: this service trusts no key these packages are signed with. Start it with\n"
               "        -K models/trust -c models/deploy.conf, or run: scripts/run_demo.sh demo_lifecycle\n");
    }
}

/* pe must be read after the call that sets it, so evaluate the call first */
#define DO(what, expr, want_rc, want_pe) do { pe = 0; int _rc = (expr); step(what, _rc, pe, want_rc, want_pe); } while (0)

static int plan(scoreai_t c, const char *expect_version)
{
    scoreai_session_t s;
    scoreai_model_info_t info;
    int pe = 0, rc = scoreai_load(c, "planner", "^1.0.0", &s, &info, &pe);
    if (rc) { step("load planner", rc, pe, SCOREAI_EOK, 0); return rc; }
    const char *scene = "SCENE cyclist 12m left 50kmh dry\n";
    char out[256];
    scoreai_request_t rq = { .input = scene, .input_size = strlen(scene), .output = out,
                             .output_capacity = sizeof(out) - 1 };
    scoreai_result_t r;
    rc = scoreai_invoke(c, s, &rq, &r);
    out[r.output_size] = '\0';
    DEMO_EXPECT(rc == SCOREAI_EOK && !strcmp(info.version, expect_version),
                "Load(planner, ^1.0.0) resolved to %s; plan: %.*s", info.version,
                (int)strcspn(out, "\n"), out);
    scoreai_unload(c, s);
    return rc;
}

int main(int argc, char **argv)
{
    const char *d = argc > 1 ? argv[1] : (getenv("SCOREAI_PKGS") ? getenv("SCOREAI_PKGS") : "models/packages");
    snprintf(dir, sizeof(dir), "%s", d);
    scoreai_t c = demo_open();
    int pe = 0;
    char n[64], v[32];

    printf("1. install planner 1.0.0\n");
    DO("register planner-1.0.0", scoreai_pkg_register(c, pkg("planner-1.0.0"), n, sizeof(n), v, sizeof(v), &pe), SCOREAI_EOK, 0);
    DO("verify   planner 1.0.0 (Ed25519 + SHA-256)", scoreai_pkg_verify(c, "planner", "1.0.0", &pe), SCOREAI_EOK, 0);
    DO("approve  planner 1.0.0 as last-known-good", scoreai_pkg_approve(c, "planner", "1.0.0", &pe), SCOREAI_EOK, 0);
    DO("activate planner 1.0.0", scoreai_pkg_activate(c, "planner", "1.0.0", &pe), SCOREAI_EOK, 0);
    plan(c, "1.0.0");

    printf("\n2. update to 1.1.0 (a client keeps its 1.0.0 session meanwhile)\n");
    scoreai_session_t pinned = 0;
    scoreai_model_info_t pinfo = { 0 };
    int pinned_ok = scoreai_load(c, "planner", "^1.0.0", &pinned, &pinfo, &pe) == SCOREAI_EOK;
    DO("register planner-1.1.0", scoreai_pkg_register(c, pkg("planner-1.1.0"), n, sizeof(n), v, sizeof(v), &pe), SCOREAI_EOK, 0);
    DO("activate planner 1.1.0 before verify", scoreai_pkg_activate(c, "planner", "1.1.0", &pe), SCOREAI_EVERIFY, SCOREAI_PKG_NOT_VERIFIED);
    DO("verify   planner 1.1.0", scoreai_pkg_verify(c, "planner", "1.1.0", &pe), SCOREAI_EOK, 0);
    DO("activate planner 1.1.0", scoreai_pkg_activate(c, "planner", "1.1.0", &pe), SCOREAI_EOK, 0);
    plan(c, "1.1.0");
    DEMO_EXPECT(pinned_ok && !strcmp(pinfo.version, "1.0.0"), "the session opened before the switch still runs %s",
                pinned_ok ? pinfo.version : "(it never opened)");
    if (pinned_ok) scoreai_unload(c, pinned);

    printf("\n3. tampered and untrusted packages are refused\n");
    DO("register tamper-bad-model", scoreai_pkg_register(c, pkg("bad/bad-model"), n, sizeof(n), v, sizeof(v), &pe), SCOREAI_EOK, 0);
    DO("verify   (one model byte flipped)", scoreai_pkg_verify(c, "tamper-bad-model", "1.0.0", &pe), SCOREAI_EVERIFY, SCOREAI_PKG_HASH_MISMATCH);
    scoreai_pkg_register(c, pkg("bad/bad-sig"), n, sizeof(n), v, sizeof(v), &pe);
    DO("verify   (signature byte flipped)", scoreai_pkg_verify(c, "tamper-bad-sig", "1.0.0", &pe), SCOREAI_EVERIFY, SCOREAI_PKG_SIGNATURE_INVALID);
    scoreai_pkg_register(c, pkg("bad/bad-manifest"), n, sizeof(n), v, sizeof(v), &pe);
    DO("verify   (manifest edited after signing)", scoreai_pkg_verify(c, "tamper-bad-manifest", "1.0.0", &pe), SCOREAI_EVERIFY, SCOREAI_PKG_SIGNATURE_INVALID);
    scoreai_pkg_register(c, pkg("bad/untrusted"), n, sizeof(n), v, sizeof(v), &pe);
    DO("verify   (signed by an untrusted key)", scoreai_pkg_verify(c, "tamper-untrusted", "1.0.0", &pe), SCOREAI_EVERIFY, SCOREAI_PKG_SIGNATURE_INVALID);
    DO("register (BOM not covered by a digest, F1)", scoreai_pkg_register(c, pkg("bad/bom-unlisted"), n, sizeof(n), v, sizeof(v), &pe), SCOREAI_EVERIFY, SCOREAI_PKG_INVALID_PACKAGE);
    DO("register (path traversal in files[])", scoreai_pkg_register(c, pkg("bad/traversal"), n, sizeof(n), v, sizeof(v), &pe), SCOREAI_EVERIFY, SCOREAI_PKG_INVALID_PACKAGE);
    DO("register (same identity, other content)", scoreai_pkg_register(c, pkg("bad/conflict"), n, sizeof(n), v, sizeof(v), &pe), SCOREAI_EVERIFY, SCOREAI_PKG_IDENTITY_CONFLICT);

    printf("\n4. rollback, and the signed rollback floor\n");
    pe = 0;
    int rc = scoreai_pkg_rollback(c, "planner", v, sizeof(v), &pe);
    step("rollback planner (1.1.0 -> last-known-good)", rc, pe, SCOREAI_EOK, 0);
    if (rc == SCOREAI_EOK) DEMO_EXPECT(!strcmp(v, "1.0.0"), "now active: %s", v);
    plan(c, "1.0.0");
    scoreai_pkg_approve(c, "planner", "1.1.0", &pe);
    scoreai_pkg_register(c, pkg("planner-1.2.0"), n, sizeof(n), v, sizeof(v), &pe);
    scoreai_pkg_verify(c, "planner", "1.2.0", &pe);
    DO("activate planner 1.2.0 (rollback.min_version 1.2.0)", scoreai_pkg_activate(c, "planner", "1.2.0", &pe), SCOREAI_EOK, 0);
    DO("rollback planner to 1.1.0 (below the floor)", scoreai_pkg_rollback(c, "planner", v, sizeof(v), &pe), SCOREAI_EVERIFY, SCOREAI_PKG_ROLLBACK_FORBIDDEN);
    plan(c, "1.2.0");

    printf("\n5. store contents\n");
    uint32_t cnt = 0;
    scoreai_pkg_info_t p;
    for (uint32_t i = 0; scoreai_pkg_list(c, i, &p, &cnt) == SCOREAI_EOK && i < cnt; i++)
        printf("   %-22s %-8s %-10s %s\n", p.name, p.version, scoreai_pkg_state_name(p.state), p.lkg ? "last-known-good" : "");

    /* leave the demo store in a state a re-run accepts */
    scoreai_pkg_activate(c, "planner", "1.0.0", &pe);
    scoreai_close(c);
    return demo_done("demo_lifecycle");
}
