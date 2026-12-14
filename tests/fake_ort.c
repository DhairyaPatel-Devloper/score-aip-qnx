/*
 * fake_ort.c - a stand-in for libonnxruntime, to test backends/backend_onnx.c
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Built as $(BUILD)/libfakeort.so and loaded by the adapter through
 * SCOREAI_ORT_LIB, exactly as the real library is. It fills in the part of
 * ONNX Runtime's C API (version 14, third_party/onnxruntime) that the adapter
 * calls, with the same signatures, so the tests can check the adapter's own
 * logic without ONNX Runtime: how it loads and refuses models, binds its
 * buffers, configures threads, passes the terminate flag, and what it does
 * when the library is too old.
 *
 * A model is text, so a test writes one with printf:
 *   FAKEORT
 *   in scan float32 1,65          one line per input: name, float32|int32, dims (-1 = dynamic)
 *   out scores float32 1,4        one line per output
 *   op stats                      stats | slow | fail
 * stats: out[0..3] = sum, max, min and mean of the input, the rest 0
 * slow:  when the input's first value is not 0, waits for the run's
 *        terminate flag (at most 20 s) and fails as ONNX Runtime does; on a
 *        zero input (the adapter's warm-up run) it answers at once
 * fail:  every run fails
 *
 * Environment: FAKE_ORT_VERSION (default "1.14.0"); FAKE_ORT_API, the highest
 * API version served (default 14); FAKE_ORT_LOG, a file that gets one line per
 * session ("session intra=1 inter=1 sequential spin=0"), run ("run") and
 * terminated run ("terminated").
 *
 * Inference itself needs the real library: point SCOREAI_ORT_LIB at one
 * and install models/packages/perception-onnx-1.1.0, the built-in perception
 * network exported to ONNX.
 */
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "onnxruntime_c_api.h"

#define FMAX 4

struct OrtStatus { OrtErrorCode code; char msg[200]; };
struct OrtEnv { int unused; };
struct OrtSessionOptions { int intra, inter, sequential, spin; };
typedef struct {
    char name[32];
    ONNXTensorElementDataType type;
    int64_t dims[8];
    size_t ndim;
} ftensor_t;
struct OrtSession { ftensor_t in[FMAX], out[FMAX]; size_t n_in, n_out; char op[16]; };
struct OrtRunOptions { atomic_int terminate; };
struct OrtMemoryInfo { int unused; };
struct OrtValue { void *data; size_t len; ONNXTensorElementDataType type; };
struct OrtTensorTypeAndShapeInfo { ftensor_t t; };
struct OrtTypeInfo { struct OrtTensorTypeAndShapeInfo tsi; };

static void flog(const char *fmt, ...)
{
    const char *p = getenv("FAKE_ORT_LOG");
    if (!p || !*p) return;
    FILE *f = fopen(p, "a");
    if (!f) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(f, fmt, ap);
    va_end(ap);
    fputc('\n', f);
    fclose(f);
}

static OrtStatus *st(OrtErrorCode code, const char *msg)
{
    OrtStatus *s = calloc(1, sizeof(*s));
    if (!s) abort();
    s->code = code;
    snprintf(s->msg, sizeof(s->msg), "%s", msg);
    return s;
}

static const char *ORT_API_CALL f_GetErrorMessage(const OrtStatus *s) { return s->msg; }
static void ORT_API_CALL f_ReleaseStatus(OrtStatus *s) { free(s); }

static OrtStatus *ORT_API_CALL f_CreateEnvWithCustomLogger(OrtLoggingFunction fn, void *param, OrtLoggingLevel lvl,
                                                           const char *logid, OrtEnv **out)
{
    static OrtEnv env;
    if (fn) fn(param, ORT_LOGGING_LEVEL_WARNING, "fake", logid, "fake_ort.c", "fake runtime ready");
    (void)lvl;
    *out = &env;
    return NULL;
}
static void ORT_API_CALL f_ReleaseEnv(OrtEnv *e) { (void)e; }

static OrtStatus *ORT_API_CALL f_CreateSessionOptions(OrtSessionOptions **out)
{
    OrtSessionOptions *o = calloc(1, sizeof(*o));
    if (!o) return st(ORT_FAIL, "out of memory");
    o->intra = o->inter = 0;      /* ONNX Runtime's default: as many threads as cores */
    o->spin = 1;
    *out = o;
    return NULL;
}
static void ORT_API_CALL f_ReleaseSessionOptions(OrtSessionOptions *o) { free(o); }
static OrtStatus *ORT_API_CALL f_SetIntraOpNumThreads(OrtSessionOptions *o, int n) { o->intra = n; return NULL; }
static OrtStatus *ORT_API_CALL f_SetInterOpNumThreads(OrtSessionOptions *o, int n) { o->inter = n; return NULL; }
static OrtStatus *ORT_API_CALL f_SetSessionExecutionMode(OrtSessionOptions *o, ExecutionMode m)
{
    o->sequential = m == ORT_SEQUENTIAL;
    return NULL;
}
static OrtStatus *ORT_API_CALL f_SetSessionGraphOptimizationLevel(OrtSessionOptions *o, GraphOptimizationLevel l)
{
    (void)o; (void)l;
    return NULL;
}
static OrtStatus *ORT_API_CALL f_AddSessionConfigEntry(OrtSessionOptions *o, const char *k, const char *v)
{
    if (strcmp(k, "session.intra_op.allow_spinning") == 0) o->spin = strcmp(v, "0") != 0;
    return NULL;
}

/* "1,65" or "-1,65" */
static int parse_dims(const char *s, ftensor_t *t)
{
    t->ndim = 0;
    while (*s && t->ndim < 8) {
        char *end;
        long v = strtol(s, &end, 10);
        if (end == s) return -1;
        t->dims[t->ndim++] = v;
        s = *end == ',' ? end + 1 : end;
        if (*end != ',' && *end) return -1;
    }
    return t->ndim ? 0 : -1;
}

static OrtStatus *ORT_API_CALL f_CreateSessionFromArray(const OrtEnv *env, const void *data, size_t len,
                                                        const OrtSessionOptions *o, OrtSession **out)
{
    (void)env;
    char txt[1024];
    if (len >= sizeof(txt) || len < 8 || memcmp(data, "FAKEORT\n", 8) != 0)
        return st(ORT_INVALID_PROTOBUF, "fake: not a fake model");
    memcpy(txt, data, len);
    txt[len] = '\0';
    OrtSession *s = calloc(1, sizeof(*s));
    if (!s) return st(ORT_FAIL, "out of memory");
    strcpy(s->op, "stats");
    for (char *line = strtok(txt + 8, "\n"); line; line = strtok(NULL, "\n")) {
        char kind[8], name[32], type[16], dims[64];
        if (sscanf(line, "op %15s", s->op) == 1) continue;
        if (sscanf(line, "%7s %31s %15s %63s", kind, name, type, dims) != 4) goto bad;
        int in = strcmp(kind, "in") == 0;
        if (!in && strcmp(kind, "out") != 0) goto bad;
        size_t *n = in ? &s->n_in : &s->n_out;
        if (*n == FMAX) goto bad;
        ftensor_t *t = in ? &s->in[(*n)++] : &s->out[(*n)++];
        snprintf(t->name, sizeof(t->name), "%s", name);
        t->type = strcmp(type, "float32") == 0 ? ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT
                : strcmp(type, "int32") == 0 ? ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32
                : ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
        if (t->type == ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED || parse_dims(dims, t)) goto bad;
    }
    flog("session intra=%d inter=%d %s spin=%d", o->intra, o->inter, o->sequential ? "sequential" : "parallel",
         o->spin);
    *out = s;
    return NULL;
bad:
    free(s);
    return st(ORT_INVALID_PROTOBUF, "fake: bad model line");
}
static void ORT_API_CALL f_ReleaseSession(OrtSession *s) { free(s); }

static OrtStatus *ORT_API_CALL f_SessionGetInputCount(const OrtSession *s, size_t *n) { *n = s->n_in; return NULL; }
static OrtStatus *ORT_API_CALL f_SessionGetOutputCount(const OrtSession *s, size_t *n) { *n = s->n_out; return NULL; }

static void *ORT_API_CALL al_alloc(OrtAllocator *a, size_t n) { (void)a; return malloc(n); }
static void ORT_API_CALL al_free(OrtAllocator *a, void *p) { (void)a; free(p); }
static const OrtMemoryInfo *ORT_API_CALL al_info(const OrtAllocator *a) { (void)a; return NULL; }
static OrtAllocator g_alloc = { ORT_API_VERSION, al_alloc, al_free, al_info };

static OrtStatus *ORT_API_CALL f_GetAllocatorWithDefaultOptions(OrtAllocator **out) { *out = &g_alloc; return NULL; }
static OrtStatus *ORT_API_CALL f_AllocatorFree(OrtAllocator *a, void *p) { a->Free(a, p); return NULL; }

static OrtStatus *name_of(const ftensor_t *t, size_t n, size_t i, OrtAllocator *a, char **out)
{
    if (i >= n) return st(ORT_INVALID_ARGUMENT, "fake: index");
    *out = a->Alloc(a, strlen(t[i].name) + 1);
    strcpy(*out, t[i].name);
    return NULL;
}
static OrtStatus *ORT_API_CALL f_SessionGetInputName(const OrtSession *s, size_t i, OrtAllocator *a, char **out)
{
    return name_of(s->in, s->n_in, i, a, out);
}
static OrtStatus *ORT_API_CALL f_SessionGetOutputName(const OrtSession *s, size_t i, OrtAllocator *a, char **out)
{
    return name_of(s->out, s->n_out, i, a, out);
}

static OrtStatus *type_of(const ftensor_t *t, size_t n, size_t i, OrtTypeInfo **out)
{
    if (i >= n) return st(ORT_INVALID_ARGUMENT, "fake: index");
    OrtTypeInfo *ti = calloc(1, sizeof(*ti));
    if (!ti) return st(ORT_FAIL, "out of memory");
    ti->tsi.t = t[i];
    *out = ti;
    return NULL;
}
static OrtStatus *ORT_API_CALL f_SessionGetInputTypeInfo(const OrtSession *s, size_t i, OrtTypeInfo **out)
{
    return type_of(s->in, s->n_in, i, out);
}
static OrtStatus *ORT_API_CALL f_SessionGetOutputTypeInfo(const OrtSession *s, size_t i, OrtTypeInfo **out)
{
    return type_of(s->out, s->n_out, i, out);
}
static OrtStatus *ORT_API_CALL f_CastTypeInfoToTensorInfo(const OrtTypeInfo *ti,
                                                          const OrtTensorTypeAndShapeInfo **out)
{
    *out = &ti->tsi;
    return NULL;
}
static OrtStatus *ORT_API_CALL f_GetTensorElementType(const OrtTensorTypeAndShapeInfo *i,
                                                      enum ONNXTensorElementDataType *out)
{
    *out = i->t.type;
    return NULL;
}
static OrtStatus *ORT_API_CALL f_GetDimensionsCount(const OrtTensorTypeAndShapeInfo *i, size_t *out)
{
    *out = i->t.ndim;
    return NULL;
}
static OrtStatus *ORT_API_CALL f_GetDimensions(const OrtTensorTypeAndShapeInfo *i, int64_t *d, size_t n)
{
    for (size_t k = 0; k < n && k < i->t.ndim; k++) d[k] = i->t.dims[k];
    return NULL;
}
static void ORT_API_CALL f_ReleaseTypeInfo(OrtTypeInfo *ti) { free(ti); }

static OrtStatus *ORT_API_CALL f_CreateRunOptions(OrtRunOptions **out)
{
    OrtRunOptions *r = calloc(1, sizeof(*r));
    if (!r) return st(ORT_FAIL, "out of memory");
    *out = r;
    return NULL;
}
static void ORT_API_CALL f_ReleaseRunOptions(OrtRunOptions *r) { free(r); }
static OrtStatus *ORT_API_CALL f_RunOptionsSetTerminate(OrtRunOptions *r) { atomic_store(&r->terminate, 1); return NULL; }
static OrtStatus *ORT_API_CALL f_RunOptionsUnsetTerminate(OrtRunOptions *r) { atomic_store(&r->terminate, 0); return NULL; }

static OrtStatus *ORT_API_CALL f_CreateCpuMemoryInfo(enum OrtAllocatorType t, enum OrtMemType m, OrtMemoryInfo **out)
{
    static OrtMemoryInfo mi;
    (void)t; (void)m;
    *out = &mi;
    return NULL;
}
static void ORT_API_CALL f_ReleaseMemoryInfo(OrtMemoryInfo *m) { (void)m; }

static OrtStatus *ORT_API_CALL f_CreateTensorWithDataAsOrtValue(const OrtMemoryInfo *info, void *data, size_t len,
                                                                const int64_t *shape, size_t ndim,
                                                                ONNXTensorElementDataType type, OrtValue **out)
{
    (void)info;
    size_t count = 1;
    for (size_t i = 0; i < ndim; i++) count *= (size_t)shape[i];
    if (type != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT || len != count * sizeof(float))
        return st(ORT_INVALID_ARGUMENT, "fake: tensor size or type");
    OrtValue *v = calloc(1, sizeof(*v));
    if (!v) return st(ORT_FAIL, "out of memory");
    v->data = data;
    v->len = len;
    v->type = type;
    *out = v;
    return NULL;
}
static void ORT_API_CALL f_ReleaseValue(OrtValue *v) { free(v); }

static OrtStatus *ORT_API_CALL f_Run(OrtSession *s, const OrtRunOptions *ro, const char *const *in_names,
                                     const OrtValue *const *ins, size_t n_in, const char *const *out_names,
                                     size_t n_out, OrtValue **outs)
{
    atomic_int *term = (atomic_int *)&ro->terminate;
    if (n_in != s->n_in || n_out != s->n_out || strcmp(in_names[0], s->in[0].name) ||
        strcmp(out_names[0], s->out[0].name))
        return st(ORT_INVALID_ARGUMENT, "fake: names or counts do not match the model");
    if (!outs[0]) return st(ORT_INVALID_ARGUMENT, "fake: the adapter binds its output; this one is not bound");
    if (atomic_load(term)) { flog("terminated"); return st(ORT_FAIL, "Exiting due to terminate flag being set to true."); }
    flog("run");
    if (strcmp(s->op, "fail") == 0) return st(ORT_FAIL, "fake: this model always fails");
    if (strcmp(s->op, "slow") == 0 && ((const float *)ins[0]->data)[0] != 0.0f) {
        for (int ms = 0; ms < 20000; ms++) {
            if (atomic_load(term)) {
                flog("terminated");
                return st(ORT_FAIL, "Exiting due to terminate flag being set to true.");
            }
            struct timespec ts = { 0, 1000000 };
            nanosleep(&ts, NULL);
        }
        return st(ORT_FAIL, "fake: slow model was never terminated");
    }
    const float *x = ins[0]->data;
    float *y = outs[0]->data;
    size_t n = ins[0]->len / sizeof(float), m = outs[0]->len / sizeof(float);
    float sum = 0, mx = x[0], mn = x[0];
    for (size_t i = 0; i < n; i++) {
        sum += x[i];
        if (x[i] > mx) mx = x[i];
        if (x[i] < mn) mn = x[i];
    }
    float r[4] = { sum, mx, mn, sum / (float)n };
    for (size_t i = 0; i < m; i++) y[i] = i < 4 ? r[i] : 0.0f;
    return NULL;
}

static const OrtApi g_api = {
    .GetErrorMessage = f_GetErrorMessage,
    .ReleaseStatus = f_ReleaseStatus,
    .CreateEnvWithCustomLogger = f_CreateEnvWithCustomLogger,
    .ReleaseEnv = f_ReleaseEnv,
    .CreateSessionOptions = f_CreateSessionOptions,
    .ReleaseSessionOptions = f_ReleaseSessionOptions,
    .SetIntraOpNumThreads = f_SetIntraOpNumThreads,
    .SetInterOpNumThreads = f_SetInterOpNumThreads,
    .SetSessionExecutionMode = f_SetSessionExecutionMode,
    .SetSessionGraphOptimizationLevel = f_SetSessionGraphOptimizationLevel,
    .AddSessionConfigEntry = f_AddSessionConfigEntry,
    .CreateSessionFromArray = f_CreateSessionFromArray,
    .ReleaseSession = f_ReleaseSession,
    .SessionGetInputCount = f_SessionGetInputCount,
    .SessionGetOutputCount = f_SessionGetOutputCount,
    .SessionGetInputName = f_SessionGetInputName,
    .SessionGetOutputName = f_SessionGetOutputName,
    .GetAllocatorWithDefaultOptions = f_GetAllocatorWithDefaultOptions,
    .AllocatorFree = f_AllocatorFree,
    .SessionGetInputTypeInfo = f_SessionGetInputTypeInfo,
    .SessionGetOutputTypeInfo = f_SessionGetOutputTypeInfo,
    .CastTypeInfoToTensorInfo = f_CastTypeInfoToTensorInfo,
    .GetTensorElementType = f_GetTensorElementType,
    .GetDimensionsCount = f_GetDimensionsCount,
    .GetDimensions = f_GetDimensions,
    .ReleaseTypeInfo = f_ReleaseTypeInfo,
    .CreateRunOptions = f_CreateRunOptions,
    .ReleaseRunOptions = f_ReleaseRunOptions,
    .RunOptionsSetTerminate = f_RunOptionsSetTerminate,
    .RunOptionsUnsetTerminate = f_RunOptionsUnsetTerminate,
    .CreateCpuMemoryInfo = f_CreateCpuMemoryInfo,
    .ReleaseMemoryInfo = f_ReleaseMemoryInfo,
    .CreateTensorWithDataAsOrtValue = f_CreateTensorWithDataAsOrtValue,
    .ReleaseValue = f_ReleaseValue,
    .Run = f_Run,
};

static const OrtApi *ORT_API_CALL f_GetApi(uint32_t version)
{
    const char *e = getenv("FAKE_ORT_API");
    uint32_t max = e && *e ? (uint32_t)strtoul(e, NULL, 10) : ORT_API_VERSION;
    return version <= max ? &g_api : NULL;
}

static const char *ORT_API_CALL f_GetVersionString(void)
{
    const char *e = getenv("FAKE_ORT_VERSION");
    return e && *e ? e : "1.14.0";
}

static const OrtApiBase g_base = { f_GetApi, f_GetVersionString };

const OrtApiBase *ORT_API_CALL OrtGetApiBase(void) { return &g_base; }
