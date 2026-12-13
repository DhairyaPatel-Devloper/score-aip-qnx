/*
 * test_pkg.c - AI Model Package parsing and lifecycle (S-CORE ai_platform PR #19)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * usage: test_pkg <fixture_dir>   (made by tests/make_fixtures.py)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "aip_pkg.h"
#include "aip_sha256.h"
#include "aip_util.h"
#include "test_util.h"

static const char *VALID =
    "{\"name\":\"tiny-classifier\",\"version\":\"1.0.0\","
    "\"hash\":\"sha256:0000000000000000000000000000000000000000000000000000000000000000\","
    "\"files\":[{\"path\":\"bom/b.json\",\"hash\":\"sha256:1111111111111111111111111111111111111111111111111111111111111111\"},"
    "{\"path\":\"model/tiny.onnx\",\"hash\":\"sha256:1111111111111111111111111111111111111111111111111111111111111111\"}],"
    "\"runtime\":\"onnxruntime>=1.17.0\","
    "\"interface\":{\"inputs\":[{\"name\":\"features\",\"dtype\":\"float32\",\"shape\":[1,4]}],"
    "\"outputs\":[{\"name\":\"scores\",\"dtype\":\"float32\",\"shape\":[1,\"n\"]}]},"
    "\"safety\":\"QM\",\"signature\":\"signatures/manifest.sig\","
    "\"rollback\":{\"min_version\":\"1.0.0\"},\"bom\":\"bom/b.json\"}";

static int parse(const char *s)
{
    aip_manifest_t m;
    return aip_manifest_parse(s, strlen(s), &m);
}

static char *replace(const char *s, const char *from, const char *to)
{
    static char buf[8192];
    const char *p = strstr(s, from);
    if (!p) return NULL;
    snprintf(buf, sizeof(buf), "%.*s%s%s", (int)(p - s), s, to, p + strlen(from));
    return buf;
}

static void test_manifest(void)
{
    aip_manifest_t m;
    CHECK_EQ(aip_manifest_parse(VALID, strlen(VALID), &m), AIP_PKGE_OK, "valid manifest");
    CHECK(strcmp(m.runtime_id, "onnxruntime") == 0 && strcmp(m.runtime_min, "1.17.0") == 0,
          "runtime split: %s / %s", m.runtime_id, m.runtime_min);
    CHECK_EQ(m.n_files, 2, "files");
    CHECK_EQ(aip_tensor_bytes(&m.inputs[0]), 16, "input bytes");
    CHECK_EQ(aip_tensor_bytes(&m.outputs[0]), 0, "dynamic output");
    CHECK(strcmp(aip_manifest_model_file(&m), "model/tiny.onnx") == 0, "model file");

    struct { const char *from, *to, *why; } bad[] = {
        { "\"safety\":\"QM\"", "\"safety\":\"ASIL_B\"", "safety must be QM" },
        { "\"version\":\"1.0.0\"", "\"version\":\"01.0.0\"", "leading zero" },
        { "\"version\":\"1.0.0\"", "\"version\":\"1.0\"", "short version" },
        { "onnxruntime>=1.17.0", "onnxruntime", "runtime without >=" },
        { "\"name\":\"tiny-classifier\"", "\"name\":\"Tiny\"", "name pattern" },
        { "model/tiny.onnx", "../tiny.onnx", "path traversal" },
        { "model/tiny.onnx", "/tiny.onnx", "absolute path" },
        { "model/tiny.onnx", "model/./tiny.onnx", "dot segment" },
        { "\"bom\":\"bom/b.json\"}", "\"bom\":\"bom/b.json\",\"extra\":1}", "extra property" },
        { "\"shape\":[1,4]", "\"shape\":[0,4]", "zero dimension" },
        { "\"shape\":[1,4]", "\"shape\":[-1,4]", "negative dimension" },
        { "\"dtype\":\"float32\",\"shape\":[1,4]", "\"dtype\":\"complex\",\"shape\":[1,4]", "dtype enum" },
        { "\"min_version\":\"1.0.0\"", "\"min_version\":\"latest\"", "rollback semver" },
        { "\"path\":\"bom/b.json\"", "\"path\":\"zz/b.json\"", "files not sorted" },
        { "sha256:0000000000000000000000000000000000000000000000000000000000000000",
          "sha256:not-a-digest", "hash format" },
        { "\"inputs\":[{\"name\":\"features\",\"dtype\":\"float32\",\"shape\":[1,4]}]",
          "\"inputs\":[]", "empty inputs" },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        char *s = replace(VALID, bad[i].from, bad[i].to);
        CHECK(s != NULL, "replace failed for %s", bad[i].why);
        if (s) CHECK(parse(s) == AIP_PKGE_INVALID_PACKAGE, "should reject: %s", bad[i].why);
    }
    char dup[8192];
    snprintf(dup, sizeof(dup), "%.*s,\"name\":\"x\"}", (int)strlen(VALID) - 1, VALID);
    CHECK(parse(dup) == AIP_PKGE_INVALID_PACKAGE, "duplicate key");
    char trail[8192];
    snprintf(trail, sizeof(trail), "%s garbage", VALID);
    CHECK(parse(trail) == AIP_PKGE_INVALID_PACKAGE, "trailing garbage");
    CHECK(parse("[]") == AIP_PKGE_INVALID_PACKAGE, "not an object");
    CHECK(parse("{") == AIP_PKGE_INVALID_PACKAGE, "truncated");
    /* every required field */
    const char *fields[] = { "\"name\"", "\"version\"", "\"hash\"", "\"runtime\"", "\"safety\"",
                             "\"signature\"", "\"bom\"" };
    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        char *s = replace(VALID, fields[i], "\"zz_unknown\"");
        if (s) CHECK(parse(s) == AIP_PKGE_INVALID_PACKAGE, "missing %s", fields[i]);
    }
}

static void test_semver(void)
{
    CHECK(aip_semver_cmp_str("1.0.0", "1.0.1") < 0, "patch");
    CHECK(aip_semver_cmp_str("1.10.0", "1.9.0") > 0, "numeric minor");
    CHECK(aip_semver_cmp_str("1.0.0-alpha", "1.0.0") < 0, "prerelease < release");
    CHECK(aip_semver_cmp_str("1.0.0-alpha", "1.0.0-alpha.1") < 0, "fewer identifiers first");
    CHECK(aip_semver_cmp_str("1.0.0-alpha.1", "1.0.0-alpha.beta") < 0, "numeric < alnum");
    CHECK(aip_semver_cmp_str("1.0.0-beta.11", "1.0.0-beta.2") > 0, "numeric identifiers");
    CHECK(aip_semver_cmp_str("1.0.0+build.1", "1.0.0") == 0, "build ignored");
    aip_semver_t v;
    CHECK(aip_semver_parse("1.2.3-rc.1+exp.sha.5114f85", &v) == 0, "full semver");
    CHECK(aip_semver_parse("1.2", &v) != 0, "short");
    CHECK(aip_semver_parse("1.2.3-01", &v) != 0, "numeric prerelease leading zero");
    CHECK_EQ(aip_constraint_ok(">=1.0.0", "1.2.0"), 1, ">=");
    CHECK_EQ(aip_constraint_ok(">=1.3.0", "1.2.0"), 0, ">= fail");
    CHECK_EQ(aip_constraint_ok("^1.0.0", "1.9.9"), 1, "^ same major");
    CHECK_EQ(aip_constraint_ok("^1.0.0", "2.0.0"), 0, "^ next major");
    CHECK_EQ(aip_constraint_ok("=1.2.0", "1.2.0"), 1, "=");
    CHECK_EQ(aip_constraint_ok("*", "0.1.0"), 1, "*");
    CHECK_EQ(aip_constraint_ok("~>1", "1.0.0"), -1, "bad constraint");
}

static void test_sha256(void)
{
    uint8_t d[32];
    char hex[65];
    aip_sha256("abc", 3, d);
    aip_hex(hex, d, 32);
    CHECK(!strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha256(abc)");
    aip_sha256("", 0, d);
    aip_hex(hex, d, 32);
    CHECK(!strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "sha256('')");
    const char *s = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    aip_sha256(s, strlen(s), d);
    aip_hex(hex, d, 32);
    CHECK(!strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"), "sha256(448 bits)");
    static uint8_t mil[1000000];
    memset(mil, 'a', sizeof(mil));
    aip_sha256_t c;
    aip_sha256_init(&c);
    for (int i = 0; i < 1000; i++) aip_sha256_update(&c, mil + i * 1000, 1000);
    aip_sha256_final(&c, d);
    aip_hex(hex, d, 32);
    CHECK(!strcmp(hex, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"), "sha256(1M a)");
}

static char store[512], trust[512], pk[512], bad[512];

static int reg(aip_pkg_store_t *s, const char *dir, const char *rel)
{
    char p[1024], n[AIP_NAME_MAX], v[AIP_VER_MAX];
    snprintf(p, sizeof(p), "%s/%s", dir, rel);
    return aip_pkg_register(s, p, n, v);
}

static void test_store(const char *fx)
{
    snprintf(store, sizeof(store), "/tmp/aip-test-store-%d", (int)getpid());
    snprintf(trust, sizeof(trust), "%s/trust", fx);
    snprintf(pk, sizeof(pk), "%s/pkgs", fx);
    snprintf(bad, sizeof(bad), "%s/bad", fx);
    aip_rmtree(store);
    aip_pkg_store_t *s = aip_pkg_open(store, trust);
    CHECK(s != NULL, "open store");
    CHECK_EQ(aip_pkg_trusted_keys(s), 1, "trusted keys");

    /* registration */
    CHECK_EQ(reg(s, pk, "perception-1.0.0"), AIP_PKGE_OK, "register perception");
    CHECK_EQ(reg(s, pk, "perception-1.0.0"), AIP_PKGE_OK, "register is idempotent");
    CHECK_EQ(reg(s, pk, "planner-1.0.0"), AIP_PKGE_OK, "register planner 1.0.0");
    CHECK_EQ(reg(s, bad, "conflict"), AIP_PKGE_IDENTITY_CONFLICT, "same identity, other content");
    CHECK_EQ(reg(s, bad, "bom-unlisted"), AIP_PKGE_INVALID_PACKAGE, "BOM must be in files (F1)");
    CHECK_EQ(reg(s, bad, "traversal"), AIP_PKGE_INVALID_PACKAGE, "path traversal");
    CHECK_EQ(reg(s, pk, "does-not-exist"), AIP_PKGE_INVALID_PACKAGE, "missing package");

    /* nothing is loadable before activation */
    aip_resolved_t r;
    CHECK_EQ(aip_pkg_resolve(s, "perception", "*", &r), AIP_PKGE_NO_ACTIVE_VERSION, "no active");
    CHECK_EQ(aip_pkg_activate(s, "perception", "1.0.0"), AIP_PKGE_NOT_VERIFIED, "activate needs verify");
    CHECK_EQ(aip_pkg_verify(s, "perception", "1.0.0"), AIP_PKGE_OK, "verify perception");
    CHECK_EQ(aip_pkg_verify(s, "perception", "9.9.9"), AIP_PKGE_NOT_FOUND, "verify unknown");
    CHECK_EQ(aip_pkg_activate(s, "perception", "1.0.0"), AIP_PKGE_OK, "activate perception");
    CHECK_EQ(aip_pkg_activate(s, "perception", "1.0.0"), AIP_PKGE_OK, "activate is idempotent");
    CHECK_EQ(aip_pkg_resolve(s, "perception", "^1.0.0", &r), AIP_PKGE_OK, "resolve perception");
    CHECK(r.blob && r.blob_len > 1000, "resolved blob %zu", r.blob_len);
    CHECK(r.backend && !strcmp(r.backend->id, "aip-native-mlp"), "backend");
    CHECK(r.monitor && r.monitor_len > 1000 && !memcmp(r.monitor, "AIPM", 4),
          "the package's operating-domain monitor comes with the model (%zu bytes)", r.monitor_len);
    aip_pkg_resolved_free(&r);
    CHECK(!r.monitor && !r.blob, "freed");
    CHECK_EQ(aip_pkg_resolve(s, "perception", ">=2.0.0", &r), AIP_PKGE_VERSION_UNSATISFIED, "constraint");
    CHECK_EQ(aip_pkg_resolve(s, "perception", "~>1", &r), AIP_PKGE_INVALID_ARGUMENT, "bad constraint");
    char ver[AIP_VER_MAX];
    CHECK_EQ(aip_pkg_resolve_light(s, "perception", "*", ver), AIP_PKGE_OK, "light resolve");
    CHECK(!strcmp(ver, "1.0.0"), "light version %s", ver);

    /* tampering is caught by verify */
    CHECK_EQ(reg(s, bad, "bad-sig"), AIP_PKGE_OK, "register does not authenticate");
    CHECK_EQ(aip_pkg_verify(s, "tamper-bad-sig", "1.0.0"), AIP_PKGE_SIGNATURE_INVALID, "flipped signature");
    CHECK_EQ(reg(s, bad, "bad-model"), AIP_PKGE_OK, "register bad-model");
    CHECK_EQ(aip_pkg_verify(s, "tamper-bad-model", "1.0.0"), AIP_PKGE_HASH_MISMATCH, "flipped model byte");
    CHECK_EQ(reg(s, bad, "bad-monitor"), AIP_PKGE_OK, "register bad-monitor");
    CHECK_EQ(aip_pkg_verify(s, "tamper-bad-monitor", "1.0.0"), AIP_PKGE_HASH_MISMATCH, "flipped monitor byte");
    CHECK_EQ(reg(s, bad, "monitor-mismatch"), AIP_PKGE_OK, "register monitor-mismatch");
    CHECK_EQ(aip_pkg_verify(s, "tamper-monitor-mismatch", "1.0.0"), AIP_PKGE_INVALID_PACKAGE,
             "a signed monitor made for another input size is refused at verify, not at first load");
    CHECK_EQ(aip_pkg_activate(s, "tamper-monitor-mismatch", "1.0.0"), AIP_PKGE_NOT_VERIFIED,
             "so it can never be activated");
    CHECK_EQ(reg(s, bad, "bad-manifest"), AIP_PKGE_OK, "register bad-manifest");
    CHECK_EQ(aip_pkg_verify(s, "tamper-bad-manifest", "1.0.0"), AIP_PKGE_SIGNATURE_INVALID, "edited manifest");
    CHECK_EQ(reg(s, bad, "untrusted"), AIP_PKGE_OK, "register untrusted");
    CHECK_EQ(aip_pkg_verify(s, "tamper-untrusted", "1.0.0"), AIP_PKGE_SIGNATURE_INVALID, "untrusted key");
    CHECK_EQ(reg(s, bad, "runtime-new"), AIP_PKGE_OK, "register runtime-new");
    CHECK_EQ(aip_pkg_verify(s, "tamper-runtime-new", "1.0.0"), AIP_PKGE_RUNTIME_INCOMPATIBLE, "runtime too old");
    CHECK_EQ(aip_pkg_activate(s, "tamper-bad-model", "1.0.0"), AIP_PKGE_NOT_VERIFIED, "cannot activate tampered");

    /* lifecycle and rollback */
    CHECK_EQ(reg(s, pk, "planner-1.1.0"), AIP_PKGE_OK, "register planner 1.1.0");
    CHECK_EQ(reg(s, pk, "planner-1.2.0"), AIP_PKGE_OK, "register planner 1.2.0");
    char rv[AIP_VER_MAX];
    CHECK_EQ(aip_pkg_rollback(s, "planner", rv), AIP_PKGE_NO_ROLLBACK_TARGET, "rollback without active");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.0.0"), AIP_PKGE_OK, "verify 1.0.0");
    CHECK_EQ(aip_pkg_activate(s, "planner", "1.0.0"), AIP_PKGE_OK, "activate 1.0.0");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.1.0"), AIP_PKGE_OK, "verify 1.1.0");
    CHECK_EQ(aip_pkg_activate(s, "planner", "1.1.0"), AIP_PKGE_OK, "activate 1.1.0");
    CHECK_EQ(aip_pkg_rollback(s, "planner", rv), AIP_PKGE_NO_ROLLBACK_TARGET, "1.0.0 not approved yet");
    CHECK_EQ(aip_pkg_approve(s, "planner", "1.0.0"), AIP_PKGE_OK, "approve 1.0.0 as last-known-good");
    /* remove (upstream finding F6) refuses what the car may need next */
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.1.0", NULL), AIP_PKGE_VERSION_IN_USE, "the active version cannot be removed");
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.0.0", NULL), AIP_PKGE_VERSION_IN_USE,
             "nor the version a rollback would select now");
    CHECK_EQ(aip_pkg_rollback(s, "planner", rv), AIP_PKGE_OK, "rollback to 1.0.0");
    CHECK(!strcmp(rv, "1.0.0"), "rolled back to %s", rv);
    CHECK_EQ(aip_pkg_resolve_light(s, "planner", "*", ver), AIP_PKGE_OK, "planner active");
    CHECK(!strcmp(ver, "1.0.0"), "active after rollback %s", ver);
    CHECK_EQ(aip_pkg_approve(s, "planner", "1.1.0"), AIP_PKGE_OK, "approve 1.1.0");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.2.0"), AIP_PKGE_OK, "verify 1.2.0");
    CHECK_EQ(aip_pkg_activate(s, "planner", "1.2.0"), AIP_PKGE_OK, "activate 1.2.0 (floor 1.2.0)");
    CHECK_EQ(aip_pkg_rollback(s, "planner", rv), AIP_PKGE_ROLLBACK_FORBIDDEN, "signed floor blocks rollback");
    CHECK_EQ(aip_pkg_resolve_light(s, "planner", "*", ver), AIP_PKGE_OK, "selection kept");
    CHECK(!strcmp(ver, "1.2.0"), "still 1.2.0 after refused rollback: %s", ver);

    /* removing versions: 1.2.0 is active and its floor rules out any
     * rollback, so 1.0.0 and 1.1.0 are free to go */
    char vd[1024];
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.2.0", NULL), AIP_PKGE_VERSION_IN_USE, "the active version stays");
    uint64_t freed = 0;
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.1.0", &freed), AIP_PKGE_OK, "remove 1.1.0");
    CHECK(freed > 100000 && freed < 20000000, "it reports the bytes it freed (%llu)", (unsigned long long)freed);
    snprintf(vd, sizeof(vd), "%s/planner/1.1.0", store);
    CHECK(!aip_file_exists(vd), "its directory is gone");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.1.0"), AIP_PKGE_NOT_FOUND, "and it is not in the store");
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.1.0", NULL), AIP_PKGE_NOT_FOUND, "removing it again: not found");
    CHECK_EQ(aip_pkg_resolve_light(s, "planner", "*", ver), AIP_PKGE_OK, "the active version still loads");
    CHECK_EQ(reg(s, pk, "planner-1.1.0"), AIP_PKGE_OK, "the same package can be registered again");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.1.0"), AIP_PKGE_OK, "and verified again");
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.0.0", NULL), AIP_PKGE_OK, "remove 1.0.0");
    CHECK_EQ(reg(s, bad, "conflict"), AIP_PKGE_IDENTITY_CONFLICT,
             "other bytes under a removed version are still an identity conflict");
    CHECK_EQ(reg(s, pk, "planner-1.0.0"), AIP_PKGE_OK, "the genuine 1.0.0 comes back");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.0.0"), AIP_PKGE_OK, "verifies");
    CHECK_EQ(aip_pkg_approve(s, "planner", "1.0.0"), AIP_PKGE_OK, "and can be approved again");
    CHECK_EQ(aip_pkg_remove(s, "planner", "9.9.9", NULL), AIP_PKGE_NOT_FOUND, "unknown version");
    CHECK_EQ(aip_pkg_remove(s, "no-such-package", "1.0.0", NULL), AIP_PKGE_NOT_FOUND, "unknown package");
    CHECK_EQ(aip_pkg_remove(s, "../planner", "1.0.0", NULL), AIP_PKGE_INVALID_ARGUMENT, "a name with a path");
    CHECK_EQ(aip_pkg_remove(s, "planner", "../1.2.0", NULL), AIP_PKGE_INVALID_ARGUMENT, "a version with a path");
    CHECK_EQ(aip_pkg_remove(s, "planner", "1.0", NULL), AIP_PKGE_INVALID_ARGUMENT, "a version that is not SemVer");
    CHECK_EQ(aip_pkg_remove(s, "planner", "", NULL), AIP_PKGE_INVALID_ARGUMENT, "an empty version");
    /* a removal cut short (power lost mid-delete) leaves a hidden directory
     * the store never lists; the next start deletes it */
    snprintf(vd, sizeof(vd), "%s/planner/.removing.1.1.0.4242/model", store);
    CHECK_EQ(aip_mkdirs(vd, 0755), 0, "leftover of an interrupted removal");
    aip_pkg_close(s);
    s = aip_pkg_open(store, trust);
    CHECK(s != NULL, "reopen store");
    snprintf(vd, sizeof(vd), "%s/planner/.removing.1.1.0.4242", store);
    CHECK(!aip_file_exists(vd), "reopening the store finishes the interrupted removal");
    CHECK_EQ(aip_pkg_resolve_light(s, "planner", "*", ver), AIP_PKGE_OK, "planner still active after reopen");

    /* a file changed in the store after verification is caught at Load */
    char p[1024];
    snprintf(p, sizeof(p), "%s/perception/1.0.0/model/perception.aipw", store);
    FILE *f = fopen(p, "r+b");
    CHECK(f != NULL, "open store copy");
    if (f) {
        fseek(f, 100, SEEK_SET);
        int ch = fgetc(f);
        fseek(f, 100, SEEK_SET);
        fputc(ch ^ 1, f);
        fclose(f);
    }
    CHECK_EQ(aip_pkg_resolve(s, "perception", "*", &r), AIP_PKGE_NOT_VERIFIED, "tampered after verify");
    CHECK_EQ(aip_pkg_resolve(s, "perception", "*", &r), AIP_PKGE_NOT_VERIFIED, "record was dropped");

    /* listing */
    aip_msg_pkg_list_t l;
    memset(&l, 0, sizeof(l));
    l.index = 0;
    CHECK_EQ(aip_pkg_list(s, 0, &l), 0, "list");
    CHECK(l.count >= 9, "list count %u", l.count);
    int seen_active = 0, seen_inactive = 0;
    for (uint32_t i = 0; i < l.count; i++) {
        aip_msg_pkg_list_t e;
        memset(&e, 0, sizeof(e));
        aip_pkg_list(s, i, &e);
        if (!strcmp(e.name, "planner") && !strcmp(e.version, "1.2.0")) seen_active = e.state == AIP_PKGS_ACTIVE;
        if (!strcmp(e.name, "planner") && !strcmp(e.version, "1.0.0")) seen_inactive = e.state == AIP_PKGS_INACTIVE && e.lkg;
    }
    CHECK(seen_active, "planner 1.2.0 listed active");
    CHECK(seen_inactive, "planner 1.0.0 listed inactive + lkg");
    aip_pkg_close(s);
    aip_rmtree(store);
}

/* ---- register must neither let a bad stored copy block the genuine
 * package, nor let different bytes replace an authentic one ---------- */
static void flip(const char *path, long off)
{
    FILE *f = fopen(path, "r+b");
    CHECK(f != NULL, "open %s", path);
    if (!f) return;
    fseek(f, off, SEEK_SET);
    int ch = fgetc(f);
    fseek(f, off, SEEK_SET);
    fputc(ch ^ 0x40, f);
    fclose(f);
}

static int reg_dir(aip_pkg_store_t *s, const char *dir)
{
    char n[AIP_NAME_MAX], v[AIP_VER_MAX];
    return aip_pkg_register(s, dir, n, v);
}

static void test_register_repairs(const char *fx)
{
    char st[512], up[512], tr[512], pkgs[512], p[1024], cmd[2200];
    snprintf(st, sizeof(st), "/tmp/aip-test-store2-%d", (int)getpid());
    snprintf(up, sizeof(up), "/tmp/aip-test-upload-%d", (int)getpid());
    snprintf(tr, sizeof(tr), "%s/trust", fx);
    snprintf(pkgs, sizeof(pkgs), "%s/pkgs", fx);
    aip_rmtree(st);
    aip_rmtree(up);
    aip_mkdirs(up, 0755);
    snprintf(cmd, sizeof(cmd), "cp -R '%s/perception-1.0.0' '%s/poison' && cp -R '%s/planner-1.0.0' '%s/squat'",
             pkgs, up, pkgs, up);
    CHECK(system(cmd) == 0, "copy upload fixtures");
    snprintf(p, sizeof(p), "%s/poison/model/perception.aipw", up);
    flip(p, 300);                                   /* valid manifest + signature, edited model */
    snprintf(p, sizeof(p), "%s/squat/signatures/manifest.sig", up);
    flip(p, 10);                                    /* same manifest, signature nobody trusts */
    aip_pkg_store_t *s = aip_pkg_open(st, tr);
    CHECK(s != NULL, "open second store");
    if (!s) return;

    snprintf(p, sizeof(p), "%s/poison", up);
    CHECK_EQ(reg_dir(s, p), AIP_PKGE_OK, "poisoned upload registers (register does not authenticate)");
    CHECK_EQ(aip_pkg_verify(s, "perception", "1.0.0"), AIP_PKGE_HASH_MISMATCH, "poisoned copy fails verify");
    CHECK_EQ(reg(s, pkgs, "perception-1.0.0"), AIP_PKGE_OK, "genuine package replaces the poisoned copy");
    CHECK_EQ(aip_pkg_verify(s, "perception", "1.0.0"), AIP_PKGE_OK, "genuine package verifies");
    CHECK_EQ(reg_dir(s, p), AIP_PKGE_IDENTITY_CONFLICT, "edited bytes cannot replace an authentic copy");
    CHECK_EQ(aip_pkg_verify(s, "perception", "1.0.0"), AIP_PKGE_OK, "authentic copy intact");
    CHECK_EQ(reg(s, pkgs, "perception-1.0.0"), AIP_PKGE_OK, "identical upload is idempotent");

    snprintf(p, sizeof(p), "%s/squat", up);
    CHECK_EQ(reg_dir(s, p), AIP_PKGE_OK, "unverifiable upload registers");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.0.0"), AIP_PKGE_SIGNATURE_INVALID, "squatter fails verify");
    CHECK_EQ(reg(s, pkgs, "planner-1.0.0"), AIP_PKGE_OK, "genuine planner replaces the squatter");
    CHECK_EQ(aip_pkg_verify(s, "planner", "1.0.0"), AIP_PKGE_OK, "genuine planner verifies");
    CHECK_EQ(reg(s, pkgs, "planner-1.0.0"), AIP_PKGE_OK, "large identical upload is idempotent");

    snprintf(p, sizeof(p), "%s/perception/1.0.0/model/perception.aipw", st);
    flip(p, 100);                                   /* tampered inside the store after verify */
    CHECK_EQ(aip_pkg_verify(s, "perception", "1.0.0"), AIP_PKGE_HASH_MISMATCH, "tampered store copy");
    CHECK_EQ(reg(s, pkgs, "perception-1.0.0"), AIP_PKGE_OK, "re-registering the genuine package repairs it");
    CHECK_EQ(aip_pkg_verify(s, "perception", "1.0.0"), AIP_PKGE_OK, "repaired copy verifies");
    aip_pkg_close(s);
    aip_rmtree(st);
    aip_rmtree(up);
}

int main(int argc, char **argv)
{
    test_manifest();
    test_semver();
    test_sha256();
    if (argc > 1) test_store(argv[1]);
    if (argc > 1) test_register_repairs(argv[1]);
    else fprintf(stderr, "test_pkg: no fixture dir, skipping store tests\n");
    return t_done("test_pkg");
}
