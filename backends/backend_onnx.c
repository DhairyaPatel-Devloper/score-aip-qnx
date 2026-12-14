/*
 * backend_onnx.c - ONNX Runtime adapter for QM models ("onnxruntime")
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * S-CORE's AI Platform feature request names ONNX Runtime for QM workloads,
 * and QNX lists it among the inference runtimes ported to QNX. This adapter
 * runs a model with one float32 input and one float32 output, both with fixed
 * shapes except a dynamic first (batch) dimension, which is served as a batch
 * of one, through ONNX Runtime's C API. The header in third_party/onnxruntime
 * is API version 14, so the compiler only lets us call what ONNX Runtime 1.14
 * has, and any ONNX Runtime from 1.14 on can run it.
 *
 * Each rule has a reason:
 *  - The library is opened with dlopen() when it is first needed. A build with
 *    this backend runs without ONNX Runtime installed; if the library is
 *    missing or older than 1.14, version() is "0.0.0", ONNX packages are
 *    refused at verification (RUNTIME_INCOMPATIBLE) and every other model
 *    keeps running. The library is $SCOREAI_ORT_LIB, else libonnxruntime.so.1
 *    or libonnxruntime.so on the loader's path. No package or client can
 *    choose it, and a library named in SCOREAI_ORT_LIB that fails to load is
 *    not replaced by another one.
 *  - The model is handed over as the verified bytes (CreateSessionFromArray),
 *    never as a path: what ONNX Runtime runs is what was hashed, and a model
 *    cannot reach files in the store through external-data references.
 *  - One intra-op thread, one inter-op thread, sequential execution: inference
 *    runs on the calling QM worker thread, under its SCHED_SPORADIC budget,
 *    and ONNX Runtime starts no threads of its own.
 *  - interrupt() calls RunOptionsSetTerminate(), so cancel, the client's
 *    deadline (QNX unblock pulse, Linux CANCEL) and client death stop a run
 *    that is in progress.
 *  - The input is copied into a buffer of the session before the run (it may
 *    be in shared memory the client still writes), and the output tensor is
 *    bound to a session buffer. Intermediate tensors come from the arena of
 *    the model's ONNX Runtime session, which all our sessions share, and
 *    model_load() runs one inference on zeros so the arena reaches its working
 *    size first. It runs there, outside the core lock; the core holds its lock
 *    in session_create(), so creating a session runs nothing. ONNX Runtime
 *    still allocates inside Run(), against the rule in aip_backend.h, so this
 *    runtime is QM only: the service does not activate or load it in the
 *    safety domain (qm_only below).
 */
#include <dlfcn.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#include "aip_backend.h"
#include "onnxruntime_c_api.h"

#define ONNX_MAX_DIMS  8
#define ONNX_MAX_ELEMS (16u * 1024u * 1024u)   /* 64 MiB of float32 per tensor */

static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static const OrtApi *g_api;      /* NULL: ONNX Runtime is not available */
static OrtEnv *g_env;
static char g_version[32] = "0.0.0";

static void ORT_API_CALL ort_logger(void *param, OrtLoggingLevel severity, const char *category,
                                    const char *logid, const char *code_location, const char *message)
{
    (void)param; (void)severity; (void)category; (void)logid; (void)code_location;
    aip_log("onnxruntime: %s", message);
}

/* Consumes st. 1 if there was no error. */
static int ok(OrtStatus *st, const char *what)
{
    if (!st) return 1;
    aip_log("onnxruntime: %s: %s", what, g_api->GetErrorMessage(st));
    g_api->ReleaseStatus(st);
    return 0;
}

static void ort_init(void)
{
    const char *want = getenv("SCOREAI_ORT_LIB");
    const char *names[] = { want && *want ? want : NULL, "libonnxruntime.so.1", "libonnxruntime.so" };
    const char *name = NULL, *err = "not found";
    void *h = NULL;
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]) && !h; i++) {
        if (!names[i]) continue;
        name = names[i];
        h = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            const char *e = dlerror();
            err = e ? e : "not found";
            if (i == 0) break;         /* the integrator named this one: no other */
        }
    }
    if (!h) {
        aip_log("onnxruntime: cannot load %s (%s); ONNX packages are refused",
                names[0] ? names[0] : "libonnxruntime.so.1 or libonnxruntime.so", err);
        return;
    }
    const OrtApiBase *(*get_base)(void) = NULL;
    void *sym = dlsym(h, "OrtGetApiBase");
    memcpy(&get_base, &sym, sizeof(sym));
    const OrtApiBase *base = get_base ? get_base() : NULL;
    if (!base) {
        aip_log("onnxruntime: %s has no OrtGetApiBase; ONNX packages are refused", name);
        return;
    }
    const OrtApi *api = base->GetApi(ORT_API_VERSION);
    if (!api) {
        aip_log("onnxruntime: %s is %s; API version %d (ONNX Runtime 1.%d) or newer is needed",
                name, base->GetVersionString(), ORT_API_VERSION, ORT_API_VERSION);
        return;
    }
    OrtStatus *st = api->CreateEnvWithCustomLogger(ort_logger, NULL, ORT_LOGGING_LEVEL_WARNING,
                                                   "score-aip", &g_env);
    if (st) {
        aip_log("onnxruntime: CreateEnv: %s", api->GetErrorMessage(st));
        api->ReleaseStatus(st);
        return;
    }
    aip_strlcpy(g_version, base->GetVersionString(), sizeof(g_version));
    g_api = api;
    aip_log("onnxruntime: %s loaded from %s (C API %d)", g_version, name, ORT_API_VERSION);
}

static int ort_ready(void)
{
    pthread_once(&g_once, ort_init);
    return g_api != NULL;
}

static const char *onnx_version(void)
{
    ort_ready();
    return g_version;
}

typedef struct {
    int64_t shape[ONNX_MAX_DIMS];
    size_t  ndim, count;
    char   *name;
} onnx_tensor_t;

typedef struct {
    OrtSession   *session;
    onnx_tensor_t in, out;
    size_t        bytes;
} onnx_model_t;

typedef struct {
    onnx_model_t  *m;
    float         *in, *out;
    OrtValue      *in_val, *out_val;
    OrtRunOptions *ro;
} onnx_sess_t;

/* Name, element type and fixed shape of input or output 0 */
static int describe(OrtSession *s, int input, onnx_tensor_t *t)
{
    const char *what = input ? "input" : "output";
    size_t n = 0;
    if (!ok(input ? g_api->SessionGetInputCount(s, &n) : g_api->SessionGetOutputCount(s, &n), what))
        return -1;
    if (n != 1) {
        aip_log("onnxruntime: the model has %zu %ss; this runtime takes exactly one", n, what);
        return -1;
    }
    OrtAllocator *al = NULL;
    char *name = NULL;
    if (!ok(g_api->GetAllocatorWithDefaultOptions(&al), "allocator") ||
        !ok(input ? g_api->SessionGetInputName(s, 0, al, &name) : g_api->SessionGetOutputName(s, 0, al, &name),
            what))
        return -1;
    t->name = strdup(name);
    if (!ok(g_api->AllocatorFree(al, name), "free name") || !t->name) return -1;

    OrtTypeInfo *ti = NULL;
    const OrtTensorTypeAndShapeInfo *tsi = NULL;
    ONNXTensorElementDataType et = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
    int rc = -1;
    if (!ok(input ? g_api->SessionGetInputTypeInfo(s, 0, &ti) : g_api->SessionGetOutputTypeInfo(s, 0, &ti), what))
        return -1;
    if (!ok(g_api->CastTypeInfoToTensorInfo(ti, &tsi), what) || !tsi) {
        aip_log("onnxruntime: the model's %s is not a tensor", what);
        goto out;
    }
    if (!ok(g_api->GetTensorElementType(tsi, &et), what) || !ok(g_api->GetDimensionsCount(tsi, &t->ndim), what))
        goto out;
    if (et != ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
        aip_log("onnxruntime: the model's %s \"%s\" is not float32", what, t->name);
        goto out;
    }
    if (t->ndim == 0 || t->ndim > ONNX_MAX_DIMS ||
        !ok(g_api->GetDimensions(tsi, t->shape, t->ndim), what))
        goto out;
    t->count = 1;
    for (size_t i = 0; i < t->ndim; i++) {
        if (t->shape[i] < 0 && i == 0 && t->ndim > 1) {
            /* a dynamic batch, as PyTorch exports have: a request is one sample */
            aip_log("onnxruntime: the model's %s \"%s\" has a dynamic batch dimension; served as a "
                    "batch of one", what, t->name);
            t->shape[0] = 1;
        }
        if (t->shape[i] < 0) {
            aip_log("onnxruntime: dimension %zu of the model's %s \"%s\" is not fixed; "
                    "export the model with fixed shapes (a dynamic batch dimension is fine)", i, what, t->name);
            goto out;
        }
        if (t->shape[i] == 0) {
            aip_log("onnxruntime: dimension %zu of the model's %s \"%s\" is 0", i, what, t->name);
            goto out;
        }
        if ((uint64_t)t->shape[i] > ONNX_MAX_ELEMS / t->count) {
            aip_log("onnxruntime: the model's %s \"%s\" is over %u elements", what, t->name, ONNX_MAX_ELEMS);
            goto out;
        }
        t->count *= (size_t)t->shape[i];
    }
    rc = 0;
out:
    g_api->ReleaseTypeInfo(ti);
    return rc;
}

static void onnx_model_unload(void *model)
{
    onnx_model_t *m = model;
    if (!m) return;
    if (m->session) g_api->ReleaseSession(m->session);
    free(m->in.name);
    free(m->out.name);
    free(m);
}

static int sess_new(onnx_model_t *m, onnx_sess_t **out);
static int run(onnx_sess_t *s);
static void onnx_session_destroy(void *sess);

static int onnx_model_load(const uint8_t *blob, size_t len, const char *params, void **model)
{
    (void)params;
    if (!ort_ready()) return -1;
    onnx_model_t *m = calloc(1, sizeof(*m));
    if (!m) return -1;
    m->bytes = len;
    OrtSessionOptions *so = NULL;
    int good = ok(g_api->CreateSessionOptions(&so), "session options") &&
               ok(g_api->SetIntraOpNumThreads(so, 1), "intra-op threads") &&
               ok(g_api->SetInterOpNumThreads(so, 1), "inter-op threads") &&
               ok(g_api->SetSessionExecutionMode(so, ORT_SEQUENTIAL), "execution mode") &&
               ok(g_api->SetSessionGraphOptimizationLevel(so, ORT_ENABLE_ALL), "optimization level") &&
               ok(g_api->AddSessionConfigEntry(so, "session.intra_op.allow_spinning", "0"), "spinning") &&
               ok(g_api->CreateSessionFromArray(g_env, blob, len, so, &m->session), "load model") &&
               describe(m->session, 1, &m->in) == 0 && describe(m->session, 0, &m->out) == 0;
    if (so) g_api->ReleaseSessionOptions(so);
    /* one run on zeros, here and not in session_create() (the core holds its
     * lock there): the shared arena grows before the first request, and a
     * model that cannot run is refused at load */
    onnx_sess_t *warm = NULL;
    if (good && (sess_new(m, &warm) != 0 || run(warm) != 0)) {
        aip_log("onnxruntime: the model does not run on a zero input");
        good = 0;
    }
    if (warm) onnx_session_destroy(warm);
    if (!good) {
        onnx_model_unload(m);
        return -1;
    }
    *model = m;
    return 0;
}

static void onnx_session_destroy(void *sess)
{
    onnx_sess_t *s = sess;
    if (!s) return;
    if (s->in_val) g_api->ReleaseValue(s->in_val);
    if (s->out_val) g_api->ReleaseValue(s->out_val);
    if (s->ro) g_api->ReleaseRunOptions(s->ro);
    free(s->in);
    free(s->out);
    free(s);
}

/* One run on the session's input buffer; logs ONNX Runtime's reason on failure */
static int run(onnx_sess_t *s)
{
    const char *in_names[1] = { s->m->in.name }, *out_names[1] = { s->m->out.name };
    const OrtValue *ins[1] = { s->in_val };
    OrtValue *outs[1] = { s->out_val };   /* bound: Run() writes into s->out */
    return ok(g_api->Run(s->m->session, s->ro, in_names, ins, 1, out_names, 1, outs), "run") ? 0 : -1;
}

/* Buffers, bound tensors and run options for one session; runs nothing */
static int sess_new(onnx_model_t *m, onnx_sess_t **out)
{
    onnx_sess_t *s = calloc(1, sizeof(*s));
    if (!s) return -1;
    s->m = m;
    s->in = calloc(m->in.count, sizeof(float));
    s->out = calloc(m->out.count, sizeof(float));
    OrtMemoryInfo *mi = NULL;
    int good = s->in && s->out && ok(g_api->CreateRunOptions(&s->ro), "run options") &&
               ok(g_api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &mi), "memory info") &&
               ok(g_api->CreateTensorWithDataAsOrtValue(mi, s->in, m->in.count * sizeof(float), m->in.shape,
                                                        m->in.ndim, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                                                        &s->in_val), "input tensor") &&
               ok(g_api->CreateTensorWithDataAsOrtValue(mi, s->out, m->out.count * sizeof(float), m->out.shape,
                                                        m->out.ndim, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                                                        &s->out_val), "output tensor");
    if (mi) g_api->ReleaseMemoryInfo(mi);
    if (!good) {
        onnx_session_destroy(s);
        return -1;
    }
    *out = s;
    return 0;
}

static int onnx_session_create(void *model, void **sess)
{
    onnx_sess_t *s = NULL;
    if (sess_new(model, &s) != 0) return -1;
    *sess = s;
    return 0;
}

static int onnx_invoke(void *sess, aip_invoke_ctx_t *ctx)
{
    onnx_sess_t *s = sess;
    onnx_model_t *m = s->m;
    ctx->out_len = 0;
    if (ctx->in_len != m->in.count * sizeof(float)) return AIP_BE_EINVAL;
    if (ctx->out_cap < m->out.count * sizeof(float)) return AIP_BE_EINVAL;
    memcpy(s->in, ctx->in, ctx->in_len);     /* snapshot: input may live in shared memory */
    /* A stop from now on reaches Run() through the terminate flag; one that
     * came earlier is seen by aip_should_stop(). */
    if (!ok(g_api->RunOptionsUnsetTerminate(s->ro), "run options")) return AIP_BE_ERROR;
    if (aip_should_stop(ctx)) return AIP_BE_STOPPED;
    const char *in_names[1] = { m->in.name }, *out_names[1] = { m->out.name };
    const OrtValue *ins[1] = { s->in_val };
    OrtValue *outs[1] = { s->out_val };
    OrtStatus *st = g_api->Run(m->session, s->ro, in_names, ins, 1, out_names, 1, outs);
    if (st) {
        int stopped = aip_should_stop(ctx);  /* the core sets the reason before interrupt() */
        if (!stopped) aip_log("onnxruntime: run failed: %s", g_api->GetErrorMessage(st));
        g_api->ReleaseStatus(st);
        return stopped ? AIP_BE_STOPPED : AIP_BE_ERROR;
    }
    memcpy(ctx->out, s->out, m->out.count * sizeof(float));
    ctx->out_len = m->out.count * sizeof(float);
    ctx->progress = 1;
    return AIP_BE_OK;
}

static void onnx_interrupt(void *sess)
{
    onnx_sess_t *s = sess;
    if (s && s->ro) ok(g_api->RunOptionsSetTerminate(s->ro), "terminate");
}

static size_t onnx_model_bytes(void *model) { return ((onnx_model_t *)model)->bytes; }

const aip_backend_t aip_backend_onnx = {
    .id = "onnxruntime",
    .version = onnx_version,
    .model_load = onnx_model_load,
    .model_unload = onnx_model_unload,
    .session_create = onnx_session_create,
    .session_destroy = onnx_session_destroy,
    .invoke = onnx_invoke,
    .interrupt = onnx_interrupt,
    .model_bytes = onnx_model_bytes,
    .dev_blob = NULL,
    .qm_only = 1,
};
