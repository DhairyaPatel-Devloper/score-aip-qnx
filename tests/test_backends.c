/*
 * test_backends.c - runtimes match the Python reference; malformed models and
 * inputs are refused; generation stops on cancel with a partial answer
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * usage: test_backends <perception.aipw> <planner.aipl> <golden_dir>
 */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "aip_backend.h"
#include "aip_util.h"
#include "test_util.h"

static void test_mlp(const char *model, const char *golden)
{
    const aip_backend_t *be = aip_backend_find("aip-native-mlp");
    CHECK(be != NULL, "mlp compiled in");
    if (!be) return;
    uint8_t *blob, *tv;
    size_t n, tn;
    CHECK_EQ(aip_read_file(model, 1 << 24, &blob, &n), 0, "read perception model");
    char p[512];
    snprintf(p, sizeof(p), "%s/perception-testvec.bin", golden);
    CHECK_EQ(aip_read_file(p, 1 << 24, &tv, &tn), 0, "read test vectors");
    void *m = NULL, *s = NULL;
    CHECK_EQ(be->model_load(blob, n, "", &m), 0, "load mlp");
    CHECK_EQ(be->session_create(m, &s), 0, "mlp session");
    uint32_t k, in, out;
    memcpy(&k, tv, 4);
    memcpy(&in, tv + 4, 4);
    memcpy(&out, tv + 8, 4);
    const float *X = (const float *)(tv + 12);
    const float *E = X + (size_t)k * in;
    float maxdiff = 0;
    int argmax_ok = 0;
    for (uint32_t i = 0; i < k; i++) {
        float y[16];
        atomic_int c = 0;
        aip_invoke_ctx_t ctx = { .in = (const uint8_t *)(X + (size_t)i * in), .in_len = in * 4,
                                 .out = (uint8_t *)y, .out_cap = sizeof(y), .cancel = &c };
        CHECK_EQ(be->invoke(s, &ctx), AIP_BE_OK, "mlp invoke");
        int a = 0, b = 0;
        for (uint32_t j = 0; j < out; j++) {
            float d = fabsf(y[j] - E[(size_t)i * out + j]);
            if (d > maxdiff) maxdiff = d;
            if (y[j] > y[a]) a = (int)j;
            if (E[(size_t)i * out + j] > E[(size_t)i * out + b]) b = (int)j;
        }
        argmax_ok += a == b;
    }
    CHECK(maxdiff < 1e-3f, "max |C - numpy| = %g", maxdiff);
    CHECK_EQ(argmax_ok, (long)k, "same class as numpy on every vector");
    /* wrong input size, short output buffer */
    float y[16];
    atomic_int c = 0;
    aip_invoke_ctx_t bad = { .in = (const uint8_t *)X, .in_len = 12, .out = (uint8_t *)y,
                             .out_cap = sizeof(y), .cancel = &c };
    CHECK_EQ(be->invoke(s, &bad), AIP_BE_EINVAL, "wrong input size");
    bad.in_len = in * 4;
    bad.out_cap = 4;
    CHECK_EQ(be->invoke(s, &bad), AIP_BE_EINVAL, "output buffer too small");
    be->session_destroy(s);
    be->model_unload(m);
    /* malformed models never crash the loader */
    srand(7);
    int refused = 0;
    for (int it = 0; it < 300; it++) {
        uint8_t *mut = malloc(n);
        memcpy(mut, blob, n);
        size_t len = n;
        int kind = it % 3;
        if (kind == 0) len = (size_t)rand() % n;                                  /* truncated */
        else if (kind == 1) for (int j = 0; j < 4; j++) mut[rand() % 40] ^= (uint8_t)(1 + rand() % 255); /* header */
        else { uint32_t big = 0x7fffffff; memcpy(mut + 8 + 4 * (rand() % 3), &big, 4); }
        void *mm = NULL;
        if (be->model_load(mut, len, "", &mm) != 0) refused++;
        else be->model_unload(mm);
        free(mut);
    }
    CHECK(refused > 250, "malformed perception models refused: %d/300", refused);
    free(blob);
    free(tv);
}

typedef struct { atomic_int *flag; int delay_ms; } canceller_t;
static void *cancel_later(void *a)
{
    canceller_t *c = a;
    usleep((useconds_t)c->delay_ms * 1000);
    atomic_store(c->flag, AIP_STOP_CANCEL);
    return NULL;
}

static void test_llm(const char *model, const char *golden)
{
    const aip_backend_t *be = aip_backend_find("aip-native-llm");
    CHECK(be != NULL, "llm compiled in");
    if (!be) return;
    uint8_t *blob;
    size_t n;
    CHECK_EQ(aip_read_file(model, 1 << 26, &blob, &n), 0, "read planner model");
    void *m = NULL, *s = NULL;
    CHECK_EQ(be->model_load(blob, n, "max_new_tokens=96", &m), 0, "load llm");
    CHECK_EQ(be->session_create(m, &s), 0, "llm session");
    char p[512];
    snprintf(p, sizeof(p), "%s/planner-1.0.0.txt", golden);
    FILE *f = fopen(p, "r");
    CHECK(f != NULL, "golden file");
    char line[512];
    int total = 0, same = 0;
    while (f && fgets(line, sizeof(line), f)) {
        char *tab = strchr(line, '\t');
        if (!tab) continue;
        *tab = '\0';
        char *want = tab + 1;
        want[strcspn(want, "\n")] = '\0';
        char prompt[600], out[256];
        snprintf(prompt, sizeof(prompt), "%s\n", line);
        atomic_int c = 0;
        aip_invoke_ctx_t ctx = { .in = (const uint8_t *)prompt, .in_len = strlen(prompt),
                                 .out = (uint8_t *)out, .out_cap = sizeof(out) - 1, .cancel = &c };
        int rc = be->invoke(s, &ctx);
        out[ctx.out_len] = '\0';
        out[strcspn(out, "\n")] = '\0';
        total++;
        if (rc == AIP_BE_OK && strcmp(out, want) == 0) same++;
        else fprintf(stderr, "  mismatch: %s\n    C:  %s\n    py: %s\n", line, out, want);
    }
    if (f) fclose(f);
    CHECK(total >= 40, "golden prompts %d", total);
    CHECK_EQ(same, total, "C greedy output equals PyTorch greedy output");

    /* cancellation mid-generation keeps the prefix */
    const char *scene = "SCENE pedestrian 48m ego 36kmh icy\n";
    char out[256];
    atomic_int flag = 0;
    aip_invoke_ctx_t ctx = { .in = (const uint8_t *)scene, .in_len = strlen(scene),
                             .out = (uint8_t *)out, .out_cap = sizeof(out), .cancel = &flag };
    uint64_t t0 = aip_now_ns();
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_OK, "full run");
    uint64_t full = aip_now_ns() - t0;
    size_t full_len = ctx.out_len;
    canceller_t cc = { &flag, (int)(full * 3 / 4 / 1000000) + 1 };
    pthread_t th;
    atomic_store(&flag, 0);
    ctx.out_len = 0;
    ctx.progress = 0;
    pthread_create(&th, NULL, cancel_later, &cc);
    int rc = be->invoke(s, &ctx);
    pthread_join(th, NULL);
    if (rc == AIP_BE_STOPPED) {
        CHECK(ctx.out_len < full_len, "stopped early: %zu of %zu chars", ctx.out_len, full_len);
    } else {
        CHECK_EQ(rc, AIP_BE_OK, "finished before the cancel landed");
    }
    /* deadline in the past stops before any work */
    atomic_store(&flag, 0);
    ctx.deadline_ns = aip_now_ns() - 1;
    ctx.out_len = 0;
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_STOPPED, "expired deadline");
    CHECK_EQ(ctx.out_len, 0, "no output");
    /* invalid inputs */
    ctx.deadline_ns = 0;
    ctx.in = (const uint8_t *)"";
    ctx.in_len = 0;
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_EINVAL, "empty prompt");
    char longp[300];
    memset(longp, 'a', sizeof(longp));
    ctx.in = (const uint8_t *)longp;
    ctx.in_len = sizeof(longp);
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_EINVAL, "prompt longer than the context");
    be->session_destroy(s);
    be->model_unload(m);
    /* malformed planner models */
    int refused = 0;
    srand(11);
    for (int it = 0; it < 200; it++) {
        uint8_t *mut = malloc(n);
        memcpy(mut, blob, n);
        size_t len = it % 2 ? (size_t)rand() % n : n;
        if (!(it % 2)) mut[8 + rand() % 24] ^= (uint8_t)(1 + rand() % 255);
        void *mm = NULL;
        if (be->model_load(mut, len, "", &mm) != 0) refused++;
        else be->model_unload(mm);
        free(mut);
    }
    CHECK(refused > 150, "malformed planner models refused: %d/200", refused);
    free(blob);
}

static void test_stub(void)
{
    const aip_backend_t *be = aip_backend_find("aip-stub");
    CHECK(be != NULL, "stub compiled in");
    if (!be) return;
    uint8_t *blob;
    size_t n;
    CHECK_EQ(be->dev_blob("stub:30", &blob, &n), 0, "dev blob");
    void *m, *s;
    CHECK_EQ(be->model_load(blob, n, "", &m), 0, "stub load");
    free(blob);
    be->session_create(m, &s);
    char out[128];
    atomic_int c = 0;
    aip_invoke_ctx_t ctx = { .in = (const uint8_t *)"x", .in_len = 1, .out = (uint8_t *)out,
                             .out_cap = sizeof(out), .cancel = &c, .deadline_ns = aip_now_ns() + 10000000ull };
    uint64_t t0 = aip_now_ns();
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_STOPPED, "stub stops at the deadline");
    CHECK(aip_now_ns() - t0 < 25000000ull, "within one poll interval");
    be->session_destroy(s);
    be->model_unload(m);
    CHECK(aip_param_long("a=1 delay_ms=42 b=2", "delay_ms", 0) == 42, "param parse");
    CHECK(aip_param_long("delay_msx=3", "delay_ms", 7) == 7, "param exact key");
}

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: test_backends <perception.aipw> <planner.aipl> <golden_dir>\n"); return 2; }
    test_stub();
    test_mlp(argv[1], argv[3]);
    test_llm(argv[2], argv[3]);
    return t_done("test_backends");
}
