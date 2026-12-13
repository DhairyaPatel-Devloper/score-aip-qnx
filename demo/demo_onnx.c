/*
 * demo_onnx.c - one perception network, two runtimes, through the service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * perception 1.1.0 (aip-native-mlp, safety domain) and perception-onnx 1.1.0
 * (onnxruntime, QM domain) carry the same weights: the trainer exported both
 * files from one network (tools/train/train_perception.py). This demo installs
 * both from a packages directory, sends the trainer's 64 held-out test
 * vectors through each (models/src/perception-1.1.0/testvec.bin: inputs,
 * the scores of the trainer's own forward pass, labels) and compares the
 * scores of the two runtimes with each other and with the trainer's, the
 * class each picks, each one's accuracy against the labels, and each one's
 * round trip through the service.
 *
 *   demo_onnx [-P packages_dir] [-v testvec.bin] [-r rounds] [-T tag]
 *
 * Needs ONNX Runtime on the service's computer (SCOREAI_ORT_LIB); without it
 * the demo says so and exits 2. Exits 0 when the two runtimes pick the same
 * class for every vector and their scores differ by less than 1e-4.
 */
#include "demo_common.h"

#define MAX_OUT 16

static int install(scoreai_t c, const char *pkgs, const char *dir, const char *name, const char *ver)
{
    char path[512], n[64], v[32];
    int pe = 0;
    snprintf(path, sizeof(path), "%s/%s", pkgs, dir);
    int rc = scoreai_pkg_register(c, path, n, sizeof(n), v, sizeof(v), &pe);
    if (rc == SCOREAI_EOK) rc = scoreai_pkg_verify(c, name, ver, &pe);
    if (rc == SCOREAI_EOK) rc = scoreai_pkg_activate(c, name, ver, &pe);
    if (rc != SCOREAI_EOK)
        fprintf(stderr, "  %s %s: %s\n", name, ver,
                rc == SCOREAI_EVERIFY ? scoreai_pkg_strerror(pe) : scoreai_strerror(rc));
    return rc;
}

static const char *where(uint32_t domain)
{
    return domain == SCOREAI_DOMAIN_SAFETY ? "safety domain, served inline" : "QM domain, on a QM worker";
}

static int argmax(const float *y, uint32_t n)
{
    uint32_t a = 0;
    for (uint32_t j = 1; j < n; j++) if (y[j] > y[a]) a = j;
    return (int)a;
}

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static double pct_us(uint64_t *v, size_t n, double p)
{
    qsort(v, n, sizeof(*v), cmp_u64);
    size_t i = (size_t)(p * (double)(n - 1) + 0.5);
    return (double)v[i] / 1e3;
}

int main(int argc, char **argv)
{
    const char *pkgs = getenv("SCOREAI_PKGS") ? getenv("SCOREAI_PKGS") : "models/packages";
    const char *tvpath = "models/src/perception-1.1.0/testvec.bin", *tag = "";
    int rounds = 20, opt;
    while ((opt = getopt(argc, argv, "P:v:r:T:")) != -1) {
        if (opt == 'P') pkgs = optarg;
        else if (opt == 'v') tvpath = optarg;
        else if (opt == 'r') rounds = atoi(optarg) > 0 ? atoi(optarg) : 1;
        else if (opt == 'T') tag = optarg;
        else {
            fprintf(stderr, "usage: demo_onnx [-P packages_dir] [-v testvec.bin] [-r rounds] [-T tag]\n");
            return 2;
        }
    }
    scoreai_t c = demo_open();
    scoreai_status_t st;
    char ort[32] = "";
    if (scoreai_status(c, &st) == SCOREAI_EOK) {
        const char *p = strstr(st.backends, "onnxruntime ");
        if (p) sscanf(p + 12, "%31[^,]", ort);
    }
    if (!ort[0] || strcmp(ort, "unavailable") == 0) {
        printf("demo_onnx: ONNX Runtime is not available to this service (runtimes: %s); "
               "start it with SCOREAI_ORT_LIB=<path to libonnxruntime.so.1>\n", st.backends);
        scoreai_close(c);
        return 2;
    }

    FILE *f = fopen(tvpath, "rb");
    uint32_t hdr[3] = { 0, 0, 0 };
    if (!f || fread(hdr, sizeof(hdr), 1, f) != 1 || hdr[0] == 0 || hdr[0] > 4096 || hdr[1] == 0 ||
        hdr[1] > 4096 || hdr[2] == 0 || hdr[2] > MAX_OUT) {
        fprintf(stderr, "demo_onnx: cannot read test vectors from %s\n", tvpath);
        return 2;
    }
    uint32_t k = hdr[0], in = hdr[1], out = hdr[2];
    float *X = malloc((size_t)k * in * sizeof(float)), *E = malloc((size_t)k * out * sizeof(float));
    int32_t *Y = malloc((size_t)k * sizeof(int32_t));
    if (!X || !E || !Y || fread(X, sizeof(float), (size_t)k * in, f) != (size_t)k * in ||
        fread(E, sizeof(float), (size_t)k * out, f) != (size_t)k * out ||
        fread(Y, sizeof(int32_t), k, f) != k) {
        fprintf(stderr, "demo_onnx: %s is short\n", tvpath);
        return 2;
    }
    fclose(f);

    printf("one network, two runtimes: aip-native-mlp and onnxruntime %s\n\n", ort);
    printf("1. install both packages from %s\n", pkgs);
    int ok_n = install(c, pkgs, "perception-1.1.0", "perception", "1.1.0") == SCOREAI_EOK;
    int ok_o = install(c, pkgs, "perception-onnx-1.1.0", "perception-onnx", "1.1.0") == SCOREAI_EOK;
    DEMO_EXPECT(ok_n && ok_o, "perception 1.1.0 and perception-onnx 1.1.0 verified and active");
    scoreai_session_t sn = 0, so = 0;
    scoreai_model_info_t inf_n, inf_o;
    int pe = 0;
    int ld_n = ok_n && scoreai_load(c, "perception", "=1.1.0", &sn, &inf_n, &pe) == SCOREAI_EOK;
    int ld_o = ok_o && scoreai_load(c, "perception-onnx", "=1.1.0", &so, &inf_o, &pe) == SCOREAI_EOK;
    DEMO_EXPECT(ld_n && ld_o, "a session on each (%s: %s; %s: %s)", ld_n ? inf_n.runtime : "-",
                ld_n ? where(inf_n.domain) : "-", ld_o ? inf_o.runtime : "-", ld_o ? where(inf_o.domain) : "-");
    if (!ld_n || !ld_o) {
        scoreai_close(c);
        return 1;
    }

    printf("\n2. the %u held-out test vectors through both\n", k);
    float max_on = 0, max_or = 0, max_nr = 0;
    uint32_t agree = 0, right_n = 0, right_o = 0, answered = 0;
    for (uint32_t i = 0; i < k; i++) {
        float yn[MAX_OUT], yo[MAX_OUT];
        scoreai_request_t rn = { .input = X + (size_t)i * in, .input_size = in * sizeof(float), .output = yn,
                                 .output_capacity = sizeof(yn) };
        scoreai_request_t ro = rn;
        ro.output = yo;
        scoreai_result_t r1, r2;
        if (scoreai_invoke(c, sn, &rn, &r1) != SCOREAI_EOK || scoreai_invoke(c, so, &ro, &r2) != SCOREAI_EOK ||
            r1.output_size != out * sizeof(float) || r2.output_size != out * sizeof(float))
            continue;
        answered++;
        const float *e = E + (size_t)i * out;
        for (uint32_t j = 0; j < out; j++) {
            max_on = fmaxf(max_on, fabsf(yo[j] - yn[j]));
            max_or = fmaxf(max_or, fabsf(yo[j] - e[j]));
            max_nr = fmaxf(max_nr, fabsf(yn[j] - e[j]));
        }
        int an = argmax(yn, out), ao = argmax(yo, out);
        agree += an == ao;
        right_n += an == Y[i];
        right_o += ao == Y[i];
    }
    DEMO_EXPECT(answered == k, "both answered every vector (%u of %u)", answered, k);
    DEMO_EXPECT(agree == k, "the same class from both runtimes on %u of %u", agree, k);
    DEMO_EXPECT(max_on < 1e-4f, "scores differ by at most %.2g between the runtimes", (double)max_on);
    DEMO_EXPECT(max_or < 1e-3f && max_nr < 1e-3f,
                "and by at most %.2g (ONNX Runtime) and %.2g (built-in) from the trainer's", (double)max_or,
                (double)max_nr);
    printf("  accuracy against the labels: built-in %u/%u, ONNX Runtime %u/%u\n", right_n, k, right_o, k);

    printf("\n3. round trip through the service, %d rounds of %u vectors each\n", rounds, k);
    size_t n = (size_t)rounds * k, m = 0;
    uint64_t *tn = malloc(n * sizeof(uint64_t)), *to = malloc(n * sizeof(uint64_t));
    if (!tn || !to) return 2;
    for (int r = 0; r < rounds; r++) {
        for (uint32_t i = 0; i < k; i++, m++) {
            float y[MAX_OUT];
            scoreai_request_t rq = { .input = X + (size_t)i * in, .input_size = in * sizeof(float), .output = y,
                                     .output_capacity = sizeof(y) };
            scoreai_result_t res;
            struct timespec a, b, d;
            clock_gettime(CLOCK_MONOTONIC, &a);
            scoreai_invoke(c, sn, &rq, &res);
            clock_gettime(CLOCK_MONOTONIC, &b);
            scoreai_invoke(c, so, &rq, &res);
            clock_gettime(CLOCK_MONOTONIC, &d);
            tn[m] = (uint64_t)(b.tv_sec - a.tv_sec) * 1000000000ull + (uint64_t)b.tv_nsec - (uint64_t)a.tv_nsec;
            to[m] = (uint64_t)(d.tv_sec - b.tv_sec) * 1000000000ull + (uint64_t)d.tv_nsec - (uint64_t)b.tv_nsec;
        }
    }
    double p50n = pct_us(tn, n, 0.50), p99n = pct_us(tn, n, 0.99);
    double p50o = pct_us(to, n, 0.50), p99o = pct_us(to, n, 0.99);
    printf("  built-in (%s):  p50 %.1f us, p99 %.1f us\n", where(inf_n.domain), p50n, p99n);
    printf("  ONNX Runtime (%s):  p50 %.1f us, p99 %.1f us\n", where(inf_o.domain), p50o, p99o);

    printf("\nRESULT demo=onnx tag=%s ort=%s vectors=%u agree=%u max_diff=%.3g max_diff_ref_onnx=%.3g "
           "max_diff_ref_native=%.3g right_native=%u right_onnx=%u p50_native_us=%.1f p99_native_us=%.1f "
           "p50_onnx_us=%.1f p99_onnx_us=%.1f\n",
           tag, ort, k, agree, (double)max_on, (double)max_or, (double)max_nr, right_n, right_o, p50n, p99n, p50o,
           p99o);
    scoreai_unload(c, sn);
    scoreai_unload(c, so);
    scoreai_close(c);
    free(tn);
    free(to);
    free(X);
    free(E);
    free(Y);
    printf("demo_onnx: %s\n", demo_failures ? "FAIL" : "PASS");
    return demo_failures ? 1 : 0;
}
