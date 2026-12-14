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

#ifdef AIP_HAVE_ONNX
/* The ONNX Runtime adapter against tests/fake_ort.c, loaded through
 * SCOREAI_ORT_LIB exactly as the real library is (run_tests.sh sets it). */
typedef struct {
    const aip_backend_t *be;
    void *sess;
    aip_invoke_ctx_t *ctx;
    int rc;
} onnx_run_t;

static void *onnx_runner(void *arg)
{
    onnx_run_t *r = arg;
    r->rc = r->be->invoke(r->sess, r->ctx);
    return NULL;
}

static int file_has(const char *path, const char *text)
{
    uint8_t *b = NULL;
    size_t n = 0;
    if (!path || aip_read_file(path, 1 << 20, &b, &n) != 0) return 0;
    char *t = malloc(n + 1);
    if (!t) { free(b); return 0; }
    memcpy(t, b, n);
    t[n] = '\0';
    int hit = strstr(t, text) != NULL;
    free(t);
    free(b);
    return hit;
}

/* How many lines of the stand-in library's log are exactly text */
static int lines_in(const char *path, const char *text)
{
    FILE *f = path ? fopen(path, "r") : NULL;
    char line[256];
    int n = 0;
    while (f && fgets(line, sizeof(line), f)) {
        line[strcspn(line, "\n")] = '\0';
        if (strcmp(line, text) == 0) n++;
    }
    if (f) fclose(f);
    return n;
}

static void test_onnx(void)
{
    const aip_backend_t *be = aip_backend_find("onnxruntime");
    CHECK(be != NULL, "onnxruntime compiled in");
    if (!be) return;
    CHECK(be->qm_only == 1, "onnxruntime is refused in the safety domain");
    CHECK(be->interrupt != NULL, "onnxruntime can stop a run in progress");
    const char *lib = getenv("SCOREAI_ORT_LIB"), *flog = getenv("FAKE_ORT_LOG");
    if (!lib || !strstr(lib, "libfakeort")) {
        printf("  onnx: the rest needs SCOREAI_ORT_LIB=<build>/libfakeort.so\n");
        return;
    }
    CHECK(strcmp(be->version(), "1.14.0") == 0, "version() is the library's own (%s)", be->version());

    static const struct { const char *model, *why; } bad[] = {
        { "FAKEORT\nin a float32 1,4\nin b float32 1,4\nout y float32 1,4\n", "two inputs" },
        { "FAKEORT\nin x float32 1,65\nout y float32 1,4\nout z float32 1,4\n", "two outputs" },
        { "FAKEORT\nin x float32 1,-1\nout y float32 1,4\n", "a dynamic dimension that is not the batch" },
        { "FAKEORT\nin x float32 -1,65\nout y float32 1,-1\n", "a dynamic output dimension that is not the batch" },
        { "FAKEORT\nin x int32 1,65\nout y float32 1,4\n", "an int32 input" },
        { "FAKEORT\nin x float32 1,65\nout y int32 1,4\n", "an int32 output" },
        { "FAKEORT\nin x float32 1,65,0\nout y float32 1,4\n", "a zero dimension" },
        { "not a model at all", "bytes that are not a model" },
    };
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        void *m = NULL;
        CHECK(be->model_load((const uint8_t *)bad[i].model, strlen(bad[i].model), "", &m) != 0,
              "a model with %s is refused at load", bad[i].why);
    }
    void *m = NULL, *s = NULL;
    const char *failing = "FAKEORT\nin x float32 1,65\nout y float32 1,4\nop fail\n";
    CHECK(be->model_load((const uint8_t *)failing, strlen(failing), "", &m) != 0,
          "a model that does not run on a zero input is refused at load (its warm-up)");

    /* a dynamic first (batch) dimension, as PyTorch exports have, is served as
     * a batch of one: a request carries exactly one sample */
    const char *batched = "FAKEORT\nin scan float32 -1,65\nout scores float32 -1,4\nop stats\n";
    m = s = NULL;
    CHECK_EQ(be->model_load((const uint8_t *)batched, strlen(batched), "", &m), 0,
             "a model with a dynamic batch dimension loads");
    CHECK_EQ(m ? be->session_create(m, &s) : -99, 0, "and its session runs the warm-up as a batch of one");
    {
        float bin[65], bout[4] = { 0 };
        for (int i = 0; i < 65; i++) bin[i] = (float)i;
        atomic_int bc = AIP_STOP_NONE;
        aip_invoke_ctx_t bctx = { .in = (const uint8_t *)bin, .in_len = sizeof(bin), .out = (uint8_t *)bout,
                                  .out_cap = sizeof(bout), .cancel = &bc };
        CHECK_EQ(s ? be->invoke(s, &bctx) : -99, AIP_BE_OK, "it answers one sample");
        CHECK(bout[0] == 2080.0f && bout[1] == 64.0f && bout[2] == 0.0f, "with the right output (%g %g %g)",
              bout[0], bout[1], bout[2]);
    }
    if (s) be->session_destroy(s);
    if (m) be->model_unload(m);

    const char *stats = "FAKEORT\nin scan float32 1,65\nout scores float32 1,4\nop stats\n";
    m = s = NULL;
    int runs0 = lines_in(flog, "run");
    CHECK_EQ(be->model_load((const uint8_t *)stats, strlen(stats), "", &m), 0, "stats model loads");
    CHECK_EQ(lines_in(flog, "run"), runs0 + 1, "with one warm-up run, at load, outside the core lock");
    CHECK_EQ(be->model_bytes(m), strlen(stats), "model_bytes is the verified model's size");
    void *s2 = NULL;
    CHECK_EQ(be->session_create(m, &s), 0, "session");
    CHECK_EQ(be->session_create(m, &s2), 0, "a second session");
    CHECK_EQ(lines_in(flog, "run"), runs0 + 1,
             "creating sessions runs nothing: the core holds its lock while it does");
    be->session_destroy(s2);
    CHECK(file_has(flog, "session intra=1 inter=1 sequential spin=0"),
          "one intra-op and one inter-op thread, sequential, no spinning");
    float in[65], out[4] = { 0 };
    float sum = 0, mx = -1e30f, mn = 1e30f;
    for (int i = 0; i < 65; i++) {
        in[i] = (float)(i % 13) * 0.75f - 2.0f;
        sum += in[i];
        if (in[i] > mx) mx = in[i];
        if (in[i] < mn) mn = in[i];
    }
    atomic_int c = AIP_STOP_NONE;
    aip_invoke_ctx_t ctx = { .in = (const uint8_t *)in, .in_len = sizeof(in), .out = (uint8_t *)out,
                             .out_cap = sizeof(out), .cancel = &c };
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_OK, "invoke");
    CHECK_EQ(ctx.out_len, sizeof(out), "the whole output");
    CHECK(out[0] == sum && out[1] == mx && out[2] == mn && out[3] == sum / 65.0f,
          "the input reached the model and its output came back (%g %g %g %g)", out[0], out[1], out[2], out[3]);
    ctx.in_len = sizeof(in) - 4;
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_EINVAL, "an input of the wrong size is refused");
    ctx.in_len = sizeof(in);
    ctx.out_cap = sizeof(out) - 4;
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_EINVAL, "an output buffer that is too small is refused");
    ctx.out_cap = sizeof(out);
    atomic_store(&c, AIP_STOP_CANCEL);
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_STOPPED, "a request cancelled before its run does not run");
    CHECK_EQ(ctx.out_len, 0, "and has no output");
    atomic_store(&c, AIP_STOP_NONE);
    ctx.deadline_ns = aip_now_ns() - 1;
    CHECK_EQ(be->invoke(s, &ctx), AIP_BE_STOPPED, "a request past its deadline does not run");
    ctx.deadline_ns = 0;
    be->session_destroy(s);
    be->model_unload(m);

    /* a run in progress, stopped from another thread as the core does it:
     * reason first, then interrupt() */
    const char *slow = "FAKEORT\nin x float32 1,8\nout y float32 1,4\nop slow\n";
    m = s = NULL;
    CHECK_EQ(be->model_load((const uint8_t *)slow, strlen(slow), "", &m), 0, "slow model loads");
    CHECK_EQ(be->session_create(m, &s), 0, "slow model session");
    float sin_[8] = { 1, 2, 3, 4, 5, 6, 7, 8 }, sout[4];
    atomic_int sc = AIP_STOP_NONE;
    aip_invoke_ctx_t sctx = { .in = (const uint8_t *)sin_, .in_len = sizeof(sin_), .out = (uint8_t *)sout,
                              .out_cap = sizeof(sout), .cancel = &sc };
    onnx_run_t r = { be, s, &sctx, -99 };
    pthread_t th;
    uint64_t t0 = aip_now_ns();
    CHECK_EQ(pthread_create(&th, NULL, onnx_runner, &r), 0, "runner thread");
    usleep(30000);
    atomic_store(&sc, AIP_STOP_DEADLINE);
    uint64_t t1 = aip_now_ns();
    be->interrupt(s);
    pthread_join(th, NULL);
    uint64_t t2 = aip_now_ns();
    CHECK_EQ(r.rc, AIP_BE_STOPPED, "interrupt() stops a run in progress");
    CHECK(t2 - t1 < 200000000ull, "within 200 ms of interrupt() (%.1f ms; the run had taken %.1f ms)",
          (double)(t2 - t1) / 1e6, (double)(t1 - t0) / 1e6);
    CHECK(file_has(flog, "terminated"), "through ONNX Runtime's terminate flag");
    float zero[8] = { 0 };
    atomic_store(&sc, AIP_STOP_NONE);
    sctx.in = (const uint8_t *)zero;
    CHECK_EQ(be->invoke(s, &sctx), AIP_BE_OK, "the session runs again after a stop (flag cleared)");
    be->session_destroy(s);
    be->model_unload(m);
}
#endif

int main(int argc, char **argv)
{
    if (argc < 4) { fprintf(stderr, "usage: test_backends <perception.aipw> <planner.aipl> <golden_dir>\n"); return 2; }
    test_stub();
    test_mlp(argv[1], argv[3]);
    test_llm(argv[2], argv[3]);
#ifdef AIP_HAVE_ONNX
    test_onnx();
#endif
    return t_done("test_backends");
}
