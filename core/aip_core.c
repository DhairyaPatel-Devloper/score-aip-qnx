/*
 * aip_core.c - OS-independent service core of score-aip
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Locking: one core mutex protects the model, session, connection and job
 * lists and the QM queue. Backends always run without it. Per-model metrics
 * have their own mutex. A job holds a reference on its connection and marks
 * its session busy, so neither can be freed while the job runs.
 */
#include "aip_monitor.h"
#include "aip_core.h"
#include "aip_heartbeat.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "aip_metrics.h"
#include "aip_pkg.h"
#include "aip_util.h"
#include "aip_blackbox.h"
#include "scoreai.h"

#define MAX_RULES 32

typedef struct {
    char pattern[AIP_NAME_MAX];      /* exact name, or prefix ending in '*' */
    int  domain;
    int  max_sessions;
    long budget_us;                  /* timing admission at activation, 0 = none */
    int  mon_enforce;                /* monitor=enforce: refuse out-of-domain inputs */
    long shadow_frames;              /* frames a new version must run in shadow first, 0 = none */
    char params[160];
} deploy_rule_t;

typedef struct aip_model {
    uint32_t id;
    char     name[AIP_NAME_MAX];
    char     version[AIP_VER_MAX];
    char     runtime[48];
    const aip_backend_t *be;
    void    *be_model;
    int      domain;
    int      max_sessions;
    int      refs;                   /* sessions */
    uint32_t input_bytes, output_bytes;
    int      dev;                    /* loaded in developer mode (unsigned) */
    uint64_t cpu_ns;                 /* CPU time used by its runtime, all requests */
    int      last_prio;              /* priority the last request ran at (-1: none yet) */
    int      last_client_prio;       /* that request's client priority */
    aip_metrics_t metrics;
    aip_monitor_t *mon;              /* operating-domain monitor from the package, or NULL */
    int      mon_enforce;
    uint64_t mon_checked, mon_bounds, mon_novel, mon_refused;
    char     mon_last[64];
    struct aip_model *next;
} aip_model_t;

struct aip_session {
    uint32_t     id;
    aip_model_t *model;
    void        *be_sess;
    aip_monitor_state_t *mon_state;  /* the session's own copy and scratch for the monitor */
    int          mon_out;            /* its last input was outside the trained domain */
    aip_conn_t  *conn;
    int          busy;
    int          closing;
    aip_session_t *next;
};

struct aip_conn {
    aip_client_id_t id;
    int  refs;
    int  closed;
    int  n_sessions;
    aip_conn_t *next;
};

enum { JS_QUEUED = 1, JS_RUNNING = 2 };

/* Shadow mode: a verified version that is not active runs on copies of the
 * active version's requests, on a QM worker, and never answers. The copy is
 * taken when the active version's request is complete, so the requester
 * never waits for the shadow; a full queue drops the frame and counts it. */
#define AIP_SHADOW_MAX     4
#define SHADOW_SLOTS       32              /* frames waiting for a QM worker */
#define SHADOW_IO_MAX      4096            /* input or output bytes a frame keeps */
#define SHADOW_CLASSES     8               /* float32 outputs up to this many are classes */
#define SHADOW_LAT_KEEP    256             /* latest run times kept for the p99 */
#define SHADOW_DEADLINE_NS 1000000000ull   /* a shadow run's time when its request had no deadline */
#define SHADOW_SLICE_NS    2000000ull      /* shadow work a worker does between two requests */

typedef struct {
    uint32_t in_len, out_len;
    uint64_t budget_ns;                    /* the time the active version's client gave it */
    uint8_t  in[SHADOW_IO_MAX];
    uint8_t  out[SHADOW_IO_MAX];           /* what the active version answered */
} shadow_frame_t;

typedef struct {
    int      used;                         /* holds a record */
    int      watching;                     /* runs on the requests now */
    int      busy;                         /* a QM worker is running a frame */
    int      release;                      /* free the runtime once that frame is done */
    char     name[AIP_NAME_MAX], version[AIP_VER_MAX], against[AIP_VER_MAX];
    const aip_backend_t *be;
    void    *be_model, *be_sess;
    shadow_frame_t *ring;                  /* SHADOW_SLOTS frames; head is the next to run */
    uint8_t *out;                          /* the shadow's own answer */
    int      head, count;
    int      classes;                      /* outputs compared by their largest score; 0: byte for byte */
    atomic_int stop;
    uint64_t n, agree, differ, dropped, errors;
    uint32_t matrix[SHADOW_CLASSES][SHADOW_CLASSES];   /* [active class][shadow class] */
    float    max_diff;
    uint32_t lat_us[SHADOW_LAT_KEEP];
    int      lat_n, lat_i;
    char     note[48];
} aip_shadow_t;

struct aip_core {
    pthread_mutex_t mtx;
    pthread_cond_t  qcv;
    int      supervised;             /* started by score-aip -W */
    uint32_t restarts;               /* restarts so far, from the supervisor */
    char     last_crash[128];        /* black box summary of the previous instance */
    pthread_mutex_t adm_mtx;
    char     last_admission[160];    /* the latest timing admission, for status */
    aip_core_config_t cfg;
    aip_pkg_store_t *store;
    deploy_rule_t rules[MAX_RULES];
    int n_rules;
    aip_model_t   *models;
    aip_session_t *sessions;
    aip_conn_t    *conns;
    aip_job_t     *active;           /* queued + running jobs */
    aip_job_t     *qhead;            /* QM queue, sorted by priority then deadline */
    uint32_t next_session, next_model;
    int stopping;
    pthread_t *workers;
    int n_workers;
    char qm_desc[96];
    uint64_t t_start;
    uint64_t invokes, ok, timeouts, partials, cancels, denials, errors;
    uint32_t qdepth;
    char     safety_gate[64];        /* set by the OS layer */
    uint32_t abilities_locked;
    aip_shadow_t shadows[AIP_SHADOW_MAX];
};

/* ---------------------------------------------------------------- */
/* deployment config                                                 */
/* ---------------------------------------------------------------- */


/* key=value among space-separated words, value compared whole */
static int param_is(const char *params, const char *key, const char *value)
{
    size_t kl = strlen(key), vl = strlen(value);
    for (const char *p = params; p && *p;) {
        while (*p == ' ' || *p == '\t') p++;
        if (!strncmp(p, key, kl) && p[kl] == '=' && !strncmp(p + kl + 1, value, vl) &&
            (p[kl + 1 + vl] == '\0' || p[kl + 1 + vl] == ' ' || p[kl + 1 + vl] == '\t'))
            return 1;
        p += strcspn(p, " \t");
    }
    return 0;
}

static void load_deploy(aip_core_t *c, const char *path)
{
    c->n_rules = 0;
    if (!path) return;
    FILE *f = fopen(path, "r");
    if (!f) { aip_log("deployment config %s: %s", path, strerror(errno)); return; }
    char line[256];
    while (fgets(line, sizeof(line), f) && c->n_rules < MAX_RULES) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\0') continue;
        deploy_rule_t *r = &c->rules[c->n_rules];
        memset(r, 0, sizeof(*r));
        char dom[16] = { 0 };
        int off = 0;
        if (sscanf(p, "%63s %15s %n", r->pattern, dom, &off) < 2) continue;
        r->domain = strcmp(dom, "safety") == 0 ? AIP_DOMAIN_SAFETY : AIP_DOMAIN_QM;
        r->max_sessions = 0;
        char *rest = p + off;
        rest[strcspn(rest, "\n")] = '\0';
        r->max_sessions = (int)aip_param_long(rest, "max_sessions", 0);
        r->budget_us = aip_param_long(rest, "budget_us", 0);
        if (r->budget_us < 0) r->budget_us = 0;
        r->mon_enforce = param_is(rest, "monitor", "enforce");
        r->shadow_frames = aip_param_long(rest, "shadow_frames", 0);
        if (r->shadow_frames < 0) r->shadow_frames = 0;
        aip_strlcpy(r->params, rest, sizeof(r->params));
        c->n_rules++;
    }
    fclose(f);
}

static const deploy_rule_t *rule_for(aip_core_t *c, const char *name)
{
    for (int i = 0; i < c->n_rules; i++) {
        const char *pat = c->rules[i].pattern;
        size_t n = strlen(pat);
        if (n && pat[n - 1] == '*') {
            if (strncmp(name, pat, n - 1) == 0) return &c->rules[i];
        } else if (strcmp(name, pat) == 0) {
            return &c->rules[i];
        }
    }
    return NULL;
}

int aip_core_domain_of(aip_core_t *c, const aip_msg_load_t *m)
{
    if (m->flags & AIP_LOAD_DEV) return (m->flags & AIP_LOAD_DEV_SAFETY) ? AIP_DOMAIN_SAFETY : AIP_DOMAIN_QM;
    char name[AIP_NAME_MAX];
    aip_field(name, sizeof(name), m->name, sizeof(m->name));
    const deploy_rule_t *r = rule_for(c, name);      /* rules never change after start-up */
    return r ? r->domain : AIP_DOMAIN_QM;
}

void aip_core_set_security(aip_core_t *c, const char *safety_gate, uint32_t abilities_locked)
{
    pthread_mutex_lock(&c->mtx);
    if (safety_gate) aip_strlcpy(c->safety_gate, safety_gate, sizeof(c->safety_gate));
    c->abilities_locked = abilities_locked;
    pthread_mutex_unlock(&c->mtx);
}

/* ---------------------------------------------------------------- */
/* lifetime                                                          */
/* ---------------------------------------------------------------- */

static void *qm_worker(void *arg);
static void shadow_release_all(aip_core_t *c);

aip_core_t *aip_core_create(const aip_core_config_t *cfg)
{
    aip_core_t *c = calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->cfg = *cfg;
    if (c->cfg.max_sessions_per_conn <= 0) c->cfg.max_sessions_per_conn = 8;
    aip_mutex_init_pi(&c->mtx);
    pthread_mutex_init(&c->adm_mtx, NULL);
    pthread_cond_init(&c->qcv, NULL);
    c->next_session = 1;
    c->next_model = 1;
    c->t_start = aip_now_ns();
    const char *sup = getenv("SCOREAI_SUPERVISED"), *rs = getenv("SCOREAI_RESTARTS");
    c->supervised = sup && sup[0] == '1';
    c->restarts = rs ? (uint32_t)strtoul(rs, NULL, 10) : 0;
    aip_strlcpy(c->safety_gate, "every client allowed to load", sizeof(c->safety_gate));
    load_deploy(c, cfg->deploy_conf);
    c->store = aip_pkg_open(cfg->store_dir, cfg->trust_dir);
    if (!c->store) { free(c); return NULL; }
    {   /* without a trusted key every package is refused at verify: say so now */
        int nk = aip_pkg_trusted_keys(c->store);
        if (nk == 0)
            aip_log("trust: no public key in %s: every package will be refused at verify; start the "
                    "service with -K <directory holding the signer's .pub> (in this repository: "
                    "-K models/trust)", cfg->trust_dir);
        else
            aip_log("trust: %d public key%s in %s", nk, nk == 1 ? "" : "s", cfg->trust_dir);
    }
    if (cfg->endpoint) aip_bb_open(cfg->endpoint, c->last_crash, sizeof(c->last_crash));
    snprintf(c->qm_desc, sizeof(c->qm_desc), "inline (no QM workers)");
    if (cfg->qm.workers > 0) {
        c->workers = calloc((size_t)cfg->qm.workers, sizeof(pthread_t));
        for (int i = 0; c->workers && i < cfg->qm.workers; i++) {
            char desc[96];
            if (aip_platform_start_qm_worker(&c->workers[i], qm_worker, c, &cfg->qm,
                                             desc, sizeof(desc)) == 0) {
                c->n_workers++;
                aip_strlcpy(c->qm_desc, desc, sizeof(c->qm_desc));
            }
        }
        if (c->n_workers == 0) aip_log("no QM worker could start; QM jobs run inline");
    }
    return c;
}

static void free_session_locked(aip_core_t *c, aip_session_t *s);
static void model_free_locked(aip_core_t *c, aip_model_t *m);

void aip_core_destroy(aip_core_t *c)
{
    if (!c) return;
    pthread_mutex_lock(&c->mtx);
    c->stopping = 1;
    pthread_cond_broadcast(&c->qcv);
    pthread_mutex_unlock(&c->mtx);
    for (int i = 0; i < c->n_workers; i++) pthread_join(c->workers[i], NULL);
    free(c->workers);
    shadow_release_all(c);                 /* no worker is left to be running one */
    pthread_mutex_lock(&c->mtx);
    while (c->sessions) free_session_locked(c, c->sessions);
    while (c->models) model_free_locked(c, c->models);
    while (c->conns) { aip_conn_t *n = c->conns->next; free(c->conns); c->conns = n; }
    pthread_mutex_unlock(&c->mtx);
    aip_pkg_close(c->store);
    aip_bb_close();
    pthread_cond_destroy(&c->qcv);
    pthread_mutex_destroy(&c->mtx);
    pthread_mutex_destroy(&c->adm_mtx);
    free(c);
}

const char *aip_core_qm_desc(aip_core_t *c) { return c->qm_desc; }

/* ---------------------------------------------------------------- */
/* connections                                                       */
/* ---------------------------------------------------------------- */

aip_conn_t *aip_conn_open(aip_core_t *c, const aip_client_id_t *id)
{
    aip_conn_t *k = calloc(1, sizeof(*k));
    if (!k) return NULL;
    k->id = *id;
    k->refs = 1;                     /* the transport's reference */
    pthread_mutex_lock(&c->mtx);
    k->next = c->conns;
    c->conns = k;
    pthread_mutex_unlock(&c->mtx);
    return k;
}

const aip_client_id_t *aip_conn_id(const aip_conn_t *k) { return &k->id; }

static void conn_unref_locked(aip_core_t *c, aip_conn_t *k)
{
    if (--k->refs > 0) return;
    for (aip_conn_t **pp = &c->conns; *pp; pp = &(*pp)->next) {
        if (*pp == k) { *pp = k->next; break; }
    }
    free(k);
}

static void model_free_locked(aip_core_t *c, aip_model_t *m)
{
    for (aip_model_t **pp = &c->models; *pp; pp = &(*pp)->next) {
        if (*pp == m) { *pp = m->next; break; }
    }
    m->be->model_unload(m->be_model);
    aip_monitor_free(m->mon);
    aip_metrics_destroy(&m->metrics);
    free(m);
}

/* Signed models stay resident (with their metrics) after the last session
 * closes, so the next Load does not re-read and re-hash them. Developer-mode
 * models are freed. A resident model is evicted when another version of the
 * same package is loaded. */
static void model_unref_locked(aip_core_t *c, aip_model_t *m)
{
    if (--m->refs > 0) return;
    if (!m->dev) return;
    for (aip_model_t **pp = &c->models; *pp; pp = &(*pp)->next) {
        if (*pp == m) { *pp = m->next; break; }
    }
    m->be->model_unload(m->be_model);
    aip_monitor_free(m->mon);
    aip_metrics_destroy(&m->metrics);
    free(m);
}

static void free_session_locked(aip_core_t *c, aip_session_t *s)
{
    for (aip_session_t **pp = &c->sessions; *pp; pp = &(*pp)->next) {
        if (*pp == s) { *pp = s->next; break; }
    }
    s->model->be->session_destroy(s->be_sess);
    aip_monitor_state_free(s->mon_state);
    if (s->conn) s->conn->n_sessions--;
    model_unref_locked(c, s->model);
    free(s);
}

static void job_complete_bookkeeping_locked(aip_core_t *c, aip_job_t *j);

void aip_conn_close(aip_core_t *c, aip_conn_t *k)
{
    aip_job_t *done = NULL;
    pthread_mutex_lock(&c->mtx);
    k->closed = 1;
    /* queued jobs of this client complete now; running ones are told to stop */
    for (aip_job_t *j = c->active; j;) {
        aip_job_t *next = j->anext;
        if (j->conn == k) {
            if (j->state == JS_QUEUED) {
                for (aip_job_t **pp = &c->qhead; *pp; pp = &(*pp)->qnext)
                    if (*pp == j) { *pp = j->qnext; c->qdepth--; break; }
                j->result = SCOREAI_ECANCEL;
                job_complete_bookkeeping_locked(c, j);
                j->qnext = done;
                done = j;
            } else {
                atomic_store(&j->cancel, AIP_STOP_DISCONNECT);
                if (j->sess && j->sess->model->be->interrupt)
                    j->sess->model->be->interrupt(j->sess->be_sess);
            }
        }
        j = next;
    }
    for (aip_session_t *s = c->sessions; s;) {
        aip_session_t *next = s->next;
        if (s->conn == k) {
            if (s->busy) s->closing = 1;        /* freed when its job finishes */
            else free_session_locked(c, s);
        }
        s = next;
    }
    conn_unref_locked(c, k);
    pthread_mutex_unlock(&c->mtx);
    while (done) {
        aip_job_t *n = done->qnext;
        done->complete(done);
        done = n;
    }
}

/* ---------------------------------------------------------------- */
/* models and sessions                                               */
/* ---------------------------------------------------------------- */

static aip_model_t *find_model_locked(aip_core_t *c, const char *name, const char *version, int dev)
{
    for (aip_model_t *m = c->models; m; m = m->next)
        if (m->dev == dev && strcmp(m->name, name) == 0 && strcmp(m->version, version) == 0) return m;
    return NULL;
}

static int count_sessions_locked(aip_core_t *c, aip_model_t *m)
{
    int n = 0;
    for (aip_session_t *s = c->sessions; s; s = s->next) if (s->model == m) n++;
    return n;
}

static int session_new_locked(aip_core_t *c, aip_conn_t *k, aip_model_t *mod, aip_msg_load_t *m)
{
    if (k->closed) return SCOREAI_ECANCEL;
    if (k->n_sessions >= c->cfg.max_sessions_per_conn) return SCOREAI_EBUSY;
    if (mod->max_sessions > 0 && count_sessions_locked(c, mod) >= mod->max_sessions)
        return SCOREAI_EBUSY;
    aip_session_t *s = calloc(1, sizeof(*s));
    if (!s) return SCOREAI_EINTERNAL;
    if (mod->be->session_create(mod->be_model, &s->be_sess) != 0) {
        free(s);
        return SCOREAI_EBACKEND;
    }
    if (mod->mon && !(s->mon_state = aip_monitor_state_new(mod->mon))) {
        mod->be->session_destroy(s->be_sess);
        free(s);
        return SCOREAI_EINTERNAL;
    }
    mod->refs++;
    s->id = c->next_session++;
    if (c->next_session == 0) c->next_session = 1;
    s->model = mod;
    s->conn = k;
    k->n_sessions++;
    s->next = c->sessions;
    c->sessions = s;
    m->session_id = s->id;
    aip_strlcpy(m->version, mod->version, sizeof(m->version));
    aip_strlcpy(m->runtime, mod->runtime, sizeof(m->runtime));
    m->domain = (uint32_t)mod->domain;
    m->input_bytes = mod->input_bytes;
    m->output_bytes = mod->output_bytes;
    AIP_DEBUG("load %s %s -> session %u (%s, %s)", mod->name, mod->version, s->id, mod->runtime,
              mod->domain == AIP_DOMAIN_SAFETY ? "safety" : "qm");
    return SCOREAI_EOK;
}

static int load_impl(aip_core_t *c, aip_conn_t *k, aip_msg_load_t *m);

int aip_core_load(aip_core_t *c, aip_conn_t *k, aip_msg_load_t *m)
{
    if (!k) return SCOREAI_EINVAL;        /* every transport passes its connection */
    int r = load_impl(c, k, m);
    char name[AIP_NAME_MAX];
    aip_field(name, sizeof(name), m->name, sizeof(m->name));
    aip_bb_record(AIP_BB_LOAD, (int32_t)k->id.pid, r == SCOREAI_EOK ? m->session_id : 0,
                  r == SCOREAI_EOK ? m->domain : 0, name, r, 0, 0);
    return r;
}

static int load_impl(aip_core_t *c, aip_conn_t *k, aip_msg_load_t *m)
{
    aip_monitor_t *mon = NULL;          /* parsed from the package, owned until attached */
    char name[AIP_NAME_MAX], constraint[AIP_VER_MAX];
    aip_field(name, sizeof(name), m->name, sizeof(m->name));
    aip_field(constraint, sizeof(constraint), m->constraint, sizeof(m->constraint));
    m->session_id = 0;
    m->pkg_error = 0;
    m->version[0] = m->runtime[0] = '\0';
    int dev = (m->flags & AIP_LOAD_DEV) != 0;

    const aip_backend_t *be = NULL;
    uint8_t *blob = NULL;
    size_t blob_len = 0;
    char version[AIP_VER_MAX] = "0.0.0-dev";
    uint32_t in_bytes = 0, out_bytes = 0;

    if (dev) {
        if (!c->cfg.dev_mode) return SCOREAI_EDENIED;
        char rt[24], path[AIP_PATH_MAX];
        aip_field(rt, sizeof(rt), m->dev_backend, sizeof(m->dev_backend));
        aip_field(path, sizeof(path), m->dev_path, sizeof(m->dev_path));
        if (!name[0]) aip_strlcpy(name, "dev", sizeof(name));
        be = aip_backend_find(rt);
        if (!be || !path[0]) return SCOREAI_EINVAL;
        int r = be->dev_blob ? be->dev_blob(path, &blob, &blob_len)
                             : aip_read_file(path, AIP_MODEL_FILE_MAX, &blob, &blob_len);
        if (r) return SCOREAI_EBACKEND;
        snprintf(version, sizeof(version), "0.0.0-dev");
    } else {
        /* fast path: the selected version is already in memory */
        char sel[AIP_VER_MAX];
        int pe = aip_pkg_resolve_light(c->store, name, constraint, sel);
        if (pe) { m->pkg_error = pe; return SCOREAI_EVERIFY; }
        pthread_mutex_lock(&c->mtx);
        aip_model_t *res_mod = find_model_locked(c, name, sel, 0);
        if (res_mod) {
            int r = session_new_locked(c, k, res_mod, m);
            pthread_mutex_unlock(&c->mtx);
            return r;
        }
        pthread_mutex_unlock(&c->mtx);
        aip_resolved_t res;
        pe = aip_pkg_resolve(c->store, name, constraint, &res);
        if (pe) { m->pkg_error = pe; return SCOREAI_EVERIFY; }
        be = res.backend;
        blob = res.blob;            /* the verified bytes */
        blob_len = res.blob_len;
        aip_strlcpy(version, res.man.version, sizeof(version));
        if (res.man.n_inputs == 1) in_bytes = (uint32_t)aip_tensor_bytes(&res.man.inputs[0]);
        if (res.man.n_outputs == 1) out_bytes = (uint32_t)aip_tensor_bytes(&res.man.outputs[0]);
        if (res.monitor) {
            /* signed with the model; it must fit the model's float32 input, or
             * the model is not loaded (fail closed) */
            int fits = res.man.n_inputs == 1 && strcmp(res.man.inputs[0].dtype, "float32") == 0 &&
                       in_bytes > 0 && in_bytes % 4 == 0 &&
                       aip_monitor_load(res.monitor, res.monitor_len, in_bytes / 4, &mon) == 0;
            free(res.monitor);
            res.monitor = NULL;
            if (!fits) {
                aip_log("%s %s: its operating-domain monitor does not fit the model's input; not loaded",
                        name, version);
                free(blob);
                m->pkg_error = AIP_PKGE_INVALID_PACKAGE;
                return SCOREAI_EVERIFY;
            }
        }
    }

    const deploy_rule_t *rule = rule_for(c, name);
    int domain = rule ? rule->domain : AIP_DOMAIN_QM;    /* unknown workloads get the budget */
    if (dev) domain = (m->flags & AIP_LOAD_DEV_SAFETY) ? AIP_DOMAIN_SAFETY : AIP_DOMAIN_QM;
    const char *params = rule ? rule->params : "";
    if (domain == AIP_DOMAIN_SAFETY && be->qm_only) {
        aip_log("%s %s: runtime %s is for QM workloads and %s puts the model in the safety domain; "
                "not loaded", name, version, be->id, dev ? "the load" : "the deployment config");
        free(blob);
        aip_monitor_free(mon);
        m->pkg_error = AIP_PKGE_RUNTIME_INCOMPATIBLE;
        return SCOREAI_EVERIFY;
    }

    /* load outside the lock; another thread may race us to the same model */
    void *be_model = NULL;
    if (be->model_load(blob, blob_len, params, &be_model) != 0) {
        free(blob);
        aip_monitor_free(mon);
        return SCOREAI_EBACKEND;
    }
    free(blob);

    pthread_mutex_lock(&c->mtx);
    int rc = SCOREAI_EOK;
    aip_model_t *mod = dev ? NULL : find_model_locked(c, name, version, dev);
    if (mod) {
        be->model_unload(be_model);
        be_model = NULL;
        aip_monitor_free(mon);              /* another thread loaded it first */
        mon = NULL;
    } else {
        mod = calloc(1, sizeof(*mod));
        if (!mod) { rc = SCOREAI_EINTERNAL; goto fail; }
        mod->id = c->next_model++;
        mod->last_prio = mod->last_client_prio = -1;
        aip_strlcpy(mod->name, name, sizeof(mod->name));
        aip_strlcpy(mod->version, version, sizeof(mod->version));
        snprintf(mod->runtime, sizeof(mod->runtime), "%s %s", be->id, be->version());
        mod->be = be;
        mod->be_model = be_model;
        be_model = NULL;
        mod->domain = domain;
        mod->max_sessions = rule ? rule->max_sessions : 0;
        mod->input_bytes = in_bytes;
        mod->output_bytes = out_bytes;
        mod->dev = dev;
        mod->mon = mon;
        mon = NULL;
        mod->mon_enforce = rule ? rule->mon_enforce : 0;
        if (mod->mon)
            aip_log("%s %s: operating-domain monitor on (%u inputs, %zu bytes), %s", mod->name, mod->version,
                    (unsigned)(in_bytes / 4), aip_monitor_bytes(mod->mon),
                    mod->mon_enforce ? "out-of-domain inputs refused" : "out-of-domain inputs flagged");
        aip_metrics_init(&mod->metrics);
        mod->next = c->models;
        c->models = mod;
    }
    /* a newer selection replaces older resident versions nobody uses */
    for (aip_model_t *o = c->models; o;) {
        aip_model_t *next = o->next;
        if (o != mod && !o->dev && o->refs == 0 && strcmp(o->name, mod->name) == 0)
            model_free_locked(c, o);
        o = next;
    }
    rc = session_new_locked(c, k, mod, m);
    if (rc != SCOREAI_EOK && mod->refs == 0 && mod->dev) model_free_locked(c, mod);
    pthread_mutex_unlock(&c->mtx);
    return rc;
fail:
    pthread_mutex_unlock(&c->mtx);
    if (be_model) be->model_unload(be_model);
    aip_monitor_free(mon);
    return rc;
}

static aip_session_t *find_session_locked(aip_core_t *c, uint32_t id)
{
    for (aip_session_t *s = c->sessions; s; s = s->next) if (s->id == id) return s;
    return NULL;
}

int aip_core_unload(aip_core_t *c, aip_conn_t *k, uint32_t id)
{
    pthread_mutex_lock(&c->mtx);
    aip_session_t *s = find_session_locked(c, id);
    int rc = SCOREAI_EOK;
    if (!s || s->closing) rc = SCOREAI_ENOMODEL;
    else if (s->conn != k) rc = SCOREAI_EDENIED;
    else if (s->busy) rc = SCOREAI_EBUSY;
    else free_session_locked(c, s);
    pthread_mutex_unlock(&c->mtx);
    if (rc == SCOREAI_EOK) aip_bb_record(AIP_BB_UNLOAD, (int32_t)k->id.pid, id, 0, "", rc, 0, 0);
    return rc;
}

/* ---------------------------------------------------------------- */
/* jobs                                                              */
/* ---------------------------------------------------------------- */

static void active_add_locked(aip_core_t *c, aip_job_t *j)
{
    j->aprev = NULL;
    j->anext = c->active;
    if (c->active) c->active->aprev = j;
    c->active = j;
}

static void active_del_locked(aip_core_t *c, aip_job_t *j)
{
    if (j->aprev) j->aprev->anext = j->anext;
    else c->active = j->anext;
    if (j->anext) j->anext->aprev = j->aprev;
    j->anext = j->aprev = NULL;
}

static void count_result_locked(aip_core_t *c, int r)
{
    switch (r) {
    case SCOREAI_EOK:      c->ok++; break;
    case SCOREAI_ETIMEOUT: c->timeouts++; break;
    case SCOREAI_EPARTIAL: c->partials++; break;
    case SCOREAI_ECANCEL:  c->cancels++; break;
    default:               c->errors++; break;
    }
}

/* ---- shadow mode: frames in, comparisons out ---- */

static aip_shadow_t *shadow_find_locked(aip_core_t *c, const char *name)
{
    for (int i = 0; i < AIP_SHADOW_MAX; i++)
        if (c->shadows[i].used && strcmp(c->shadows[i].name, name) == 0) return &c->shadows[i];
    return NULL;
}

/* The active version answered: keep a copy of the request and its answer for
 * the shadow. Never waits; with the queue full the frame is dropped. */
static void shadow_feed_locked(aip_core_t *c, const aip_model_t *md, const aip_job_t *j)
{
    aip_shadow_t *sh = shadow_find_locked(c, md->name);
    if (!sh || !sh->watching || strcmp(md->version, sh->against) != 0) return;
    if (sh->count >= SHADOW_SLOTS || !j->in || !j->in_len || j->in_len > SHADOW_IO_MAX ||
        j->out_len > SHADOW_IO_MAX) {
        sh->dropped++;
        return;
    }
    shadow_frame_t *f = &sh->ring[(sh->head + sh->count) % SHADOW_SLOTS];
    memcpy(f->in, j->in, j->in_len);
    f->in_len = j->in_len;
    memcpy(f->out, j->out, j->out_len);
    f->out_len = j->out_len;
    /* the shadow gets the time the active version had: its client's deadline */
    f->budget_ns = j->deadline_ns > j->enq_ns ? j->deadline_ns - j->enq_ns : SHADOW_DEADLINE_NS;
    sh->count++;
    pthread_cond_signal(&c->qcv);
}

static aip_shadow_t *shadow_ready_locked(aip_core_t *c)
{
    for (int i = 0; i < AIP_SHADOW_MAX; i++) {
        aip_shadow_t *sh = &c->shadows[i];
        if (sh->used && sh->watching && sh->count > 0 && !sh->busy) return sh;
    }
    return NULL;
}

/* Hand the shadow's runtime and buffers to the caller, who frees them with
 * shadow_free() outside the core lock (runtimes never run under it). */
typedef struct {
    const aip_backend_t *be;
    void *be_model, *be_sess;
    shadow_frame_t *ring;
    uint8_t *out;
} shadow_res_t;

static shadow_res_t shadow_take_locked(aip_shadow_t *sh)
{
    shadow_res_t r = { sh->be, sh->be_model, sh->be_sess, sh->ring, sh->out };
    sh->be_model = sh->be_sess = NULL;
    sh->ring = NULL;
    sh->out = NULL;
    sh->count = sh->head = 0;
    sh->release = 0;
    return r;
}

static void shadow_free(shadow_res_t r)
{
    if (r.be && r.be_sess) r.be->session_destroy(r.be_sess);
    if (r.be && r.be_model) r.be->model_unload(r.be_model);
    free(r.ring);
    free(r.out);
}

static int argmax_f32(const uint8_t *p, int n)
{
    float best = 0.0f;
    int k = 0;
    for (int i = 0; i < n; i++) {
        float v;
        memcpy(&v, p + 4 * (size_t)i, sizeof(v));
        if (i == 0 || v > best) { best = v; k = i; }
    }
    return k;
}

/* A QM worker runs the oldest frame on the shadow and compares its answer
 * with the active version's. Called and returns with the core lock held. */
static void shadow_run_locked(aip_core_t *c, aip_shadow_t *sh)
{
    sh->busy = 1;
    shadow_frame_t *f = &sh->ring[sh->head];
    const aip_backend_t *be = sh->be;
    void *sess = sh->be_sess;
    uint8_t *out = sh->out;
    int classes = sh->classes;
    atomic_store(&sh->stop, AIP_STOP_NONE);
    pthread_mutex_unlock(&c->mtx);

    uint64_t t0 = aip_now_ns();
    aip_invoke_ctx_t ctx = {
        .in = f->in, .in_len = f->in_len, .out = out, .out_cap = SHADOW_IO_MAX, .out_len = 0,
        .progress = 0, .partial_ok = 0, .cancel = &sh->stop, .deadline_ns = t0 + f->budget_ns,
    };
    int rc = be->invoke(sess, &ctx);
    uint64_t dt = aip_now_ns() - t0;
    int ok = rc == AIP_BE_OK;          /* it ran; a different answer, of any length, is a difference */
    int a = 0, b = 0, same = 0;
    float diff = 0.0f;
    if (ok && classes && ctx.out_len == f->out_len) {
        a = argmax_f32(f->out, classes);
        b = argmax_f32(out, classes);
        same = a == b;
        for (int i = 0; i < classes; i++) {
            float x, y;
            memcpy(&x, f->out + 4 * i, sizeof(x));
            memcpy(&y, out + 4 * i, sizeof(y));
            float d = x > y ? x - y : y - x;
            if (d > diff) diff = d;
        }
    } else if (ok && classes) {
        classes = 0;                    /* scores of another size: not comparable class by class */
    } else if (ok) {
        same = ctx.out_len == f->out_len && memcmp(f->out, out, f->out_len) == 0;
    }

    pthread_mutex_lock(&c->mtx);
    sh->busy = 0;
    if (sh->release || !sh->ring) {
        /* stopped or replaced while the frame ran: this worker frees it */
        shadow_res_t r = shadow_take_locked(sh);
        pthread_mutex_unlock(&c->mtx);
        shadow_free(r);
        pthread_mutex_lock(&c->mtx);
        return;
    }
    sh->head = (sh->head + 1) % SHADOW_SLOTS;
    sh->count--;
    if (!ok) {
        sh->errors++;
    } else {
        sh->n++;
        if (same) sh->agree++;
        else sh->differ++;
        if (classes) {
            sh->matrix[a][b]++;
            if (diff > sh->max_diff) sh->max_diff = diff;
        }
    }
    uint64_t us = dt / 1000;
    sh->lat_us[sh->lat_i] = us > UINT32_MAX ? UINT32_MAX : (uint32_t)us;
    sh->lat_i = (sh->lat_i + 1) % SHADOW_LAT_KEEP;
    if (sh->lat_n < SHADOW_LAT_KEEP) sh->lat_n++;
}

/* Shadow frames run between real QM requests, for up to SHADOW_SLICE_NS
 * (always one frame at least), so a QM lane that never empties neither
 * starves the shadow nor waits long for it. */
static void shadow_slice_locked(aip_core_t *c)
{
    uint64_t t0 = aip_now_ns();
    aip_shadow_t *sh;
    while (!c->stopping && (sh = shadow_ready_locked(c)) != NULL) {
        shadow_run_locked(c, sh);
        if (aip_now_ns() - t0 >= SHADOW_SLICE_NS) break;
    }
}

static void shadow_release_all(aip_core_t *c)
{
    for (int i = 0; i < AIP_SHADOW_MAX; i++) {
        c->shadows[i].watching = 0;
        shadow_free(shadow_take_locked(&c->shadows[i]));
    }
}

/* Drop the job's references and free a session orphaned by a disconnect. */
static void job_complete_bookkeeping_locked(aip_core_t *c, aip_job_t *j)
{
    active_del_locked(c, j);
    j->state = 0;
    count_result_locked(c, j->result);
    aip_session_t *s = j->sess;
    if (s) {
        aip_metrics_record(&s->model->metrics, j->result, j->latency_ns + j->queue_ns);
        s->model->cpu_ns += j->cpu_ns;
        if (j->mon_flags & AIP_MON_CHECKED) {
            aip_model_t *md = s->model;
            md->mon_checked++;
            if (j->mon_flags & AIP_MON_BOUNDS) md->mon_bounds++;
            if (j->mon_flags & AIP_MON_NOVEL) md->mon_novel++;
            if (j->result == SCOREAI_EDOMAIN) md->mon_refused++;
            if (j->mon_detail[0]) aip_strlcpy(md->mon_last, j->mon_detail, sizeof(md->mon_last));
        }
        if (j->served_prio >= 0) {
            s->model->last_prio = j->served_prio;
            s->model->last_client_prio = j->client_prio;
        }
        if (j->result == SCOREAI_EOK && j->out_len && !s->model->dev) shadow_feed_locked(c, s->model, j);
        s->busy = 0;
        if (s->closing) free_session_locked(c, s);
        j->sess = NULL;
    }
    conn_unref_locked(c, j->conn);
    j->conn = NULL;
}

static void run_job(aip_job_t *j)
{
    aip_session_t *s = j->sess;
    int32_t cpid = j->conn ? (int32_t)j->conn->id.pid : 0;
    const uint8_t *in = j->in;
    if (s->mon_state) {
        /* operating-domain monitor: checks a private copy of the input, and the
         * model then runs on that copy, so it sees exactly what was checked */
        aip_monitor_result_t mr;
        const void *copy = NULL;
        if (aip_monitor_check(s->model->mon, s->mon_state, j->in, j->in_len, &mr, &copy) == 0) {
            j->mon_flags = mr.flags;
            j->mon_novelty = mr.novelty;
            memcpy(j->mon_detail, mr.detail, sizeof(j->mon_detail));
            in = copy;
            /* The black box keeps each change of the verdict (a session runs one
             * job at a time), so a post-mortem shows when inputs left the domain */
            int out = (mr.flags & (AIP_MON_BOUNDS | AIP_MON_NOVEL)) != 0;
            if (out != s->mon_out) {
                s->mon_out = out;
                float nov = mr.novelty > 0.0f ? (mr.novelty < 1e6f ? mr.novelty : 1e6f) : 0.0f;
                aip_bb_record(AIP_BB_DOMAIN, cpid, s->id, j->domain, s->model->name, out ? (int32_t)mr.flags : 0,
                              0, (uint64_t)(nov * 1000.0f) * 1000u);
            }
            if ((mr.flags & (AIP_MON_BOUNDS | AIP_MON_NOVEL)) &&
                ((j->flags & AIP_INV_IN_DOMAIN) || s->model->mon_enforce)) {
                j->result = SCOREAI_EDOMAIN;      /* refused before the model runs */
                aip_bb_record(AIP_BB_END, cpid, s->id, j->domain, s->model->name, j->result, -1, 0);
                return;
            }
        }
    }
    aip_invoke_ctx_t ctx = {
        .in = in, .in_len = j->in_len,
        .out = j->out, .out_cap = j->out_cap, .out_len = 0,
        .progress = 0, .partial_ok = (j->flags & AIP_INV_PARTIAL_OK) != 0,
        .cancel = &j->cancel, .deadline_ns = j->deadline_ns,
    };
    aip_platform_trace(AIP_TR_START, s->id, (uint32_t)(j->queue_ns / 1000));
    /* Wall time and this thread's CPU time (per-thread runtime clock): the
     * second shows what a model really costs, whatever it waited for. */
    struct timespec c0, c1;
    j->served_prio = aip_platform_cur_prio();
    aip_bb_record(AIP_BB_START, cpid, s->id, j->domain, s->model->name, 0, j->served_prio, 0);
    int cpu_ok = clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c0) == 0;
    uint64_t t0 = aip_now_ns();
    int rc = s->model->be->invoke(s->be_sess, &ctx);
    uint64_t t1 = aip_now_ns();
    if (cpu_ok && clock_gettime(CLOCK_THREAD_CPUTIME_ID, &c1) == 0)
        j->cpu_ns = (uint64_t)(c1.tv_sec - c0.tv_sec) * 1000000000ull + (uint64_t)c1.tv_nsec - (uint64_t)c0.tv_nsec;
    else
        j->cpu_ns = 0;
    j->latency_ns = t1 - t0;
    j->progress = ctx.progress;
    j->out_len = 0;
    int why = atomic_load(&j->cancel);
    switch (rc) {
    case AIP_BE_OK:
        j->out_len = (uint32_t)ctx.out_len;
        j->result = SCOREAI_EOK;
        break;
    case AIP_BE_STOPPED:
        if (why == AIP_STOP_CANCEL || why == AIP_STOP_DISCONNECT) {
            j->result = SCOREAI_ECANCEL;
        } else if (ctx.partial_ok && ctx.out_len > 0) {
            j->out_len = (uint32_t)ctx.out_len;
            j->result = SCOREAI_EPARTIAL;
        } else {
            j->result = SCOREAI_ETIMEOUT;
        }
        aip_platform_trace(why ? AIP_TR_CANCEL : AIP_TR_PARTIAL, s->id,
                           why ? (uint32_t)why : ctx.progress);
        break;
    case AIP_BE_EINVAL:
        j->result = SCOREAI_EINVAL;
        break;
    default:
        j->result = SCOREAI_EBACKEND;
        break;
    }
    aip_platform_trace(AIP_TR_DONE, s->id, (uint32_t)(j->latency_ns / 1000));
    aip_bb_record(AIP_BB_END, cpid, s->id, j->domain, s->model->name, j->result, j->served_prio, j->latency_ns);
}

static void queue_insert_locked(aip_core_t *c, aip_job_t *j)
{
    /* higher client priority first; earlier deadline first within a priority */
    aip_job_t **pp = &c->qhead;
    while (*pp) {
        aip_job_t *q = *pp;
        int before = j->client_prio > q->client_prio ||
                     (j->client_prio == q->client_prio && j->deadline_ns &&
                      (!q->deadline_ns || j->deadline_ns < q->deadline_ns));
        if (before) break;
        pp = &q->qnext;
    }
    j->qnext = *pp;
    *pp = j;
    c->qdepth++;
}

int aip_core_submit(aip_core_t *c, aip_job_t *j)
{
    j->result = SCOREAI_EOK;
    j->out_len = 0;
    j->latency_ns = j->queue_ns = j->cpu_ns = 0;
    j->served_prio = -1;
    j->progress = 0;
    j->mon_flags = 0;
    j->mon_novelty = 0.0f;
    j->mon_detail[0] = '\0';
    atomic_store(&j->cancel, AIP_STOP_NONE);
    pthread_mutex_lock(&c->mtx);
    c->invokes++;
    aip_session_t *s = find_session_locked(c, j->session_id);
    int rc = SCOREAI_EOK;
    if (!s || s->closing) rc = SCOREAI_ENOMODEL;
    else if (s->conn != j->conn) rc = SCOREAI_EDENIED;
    else if (s->busy) rc = SCOREAI_EBUSY;
    else if (j->conn->closed) rc = SCOREAI_ECANCEL;
    else if (j->deadline_ns && aip_now_ns() >= j->deadline_ns) rc = SCOREAI_ETIMEOUT;
    if (rc != SCOREAI_EOK) {
        j->result = rc;
        count_result_locked(c, rc);
        if (s && rc == SCOREAI_ETIMEOUT) aip_metrics_record(&s->model->metrics, rc, 0);
        pthread_mutex_unlock(&c->mtx);
        return AIP_SUBMIT_DONE;
    }
    s->busy = 1;
    j->sess = s;
    j->domain = (uint32_t)s->model->domain;
    j->conn->refs++;
    j->enq_ns = aip_now_ns();
    active_add_locked(c, j);
    aip_platform_trace(AIP_TR_SUBMIT, s->id, j->domain);
    if (s->model->domain == AIP_DOMAIN_QM && c->n_workers > 0 && j->complete) {
        j->state = JS_QUEUED;
        queue_insert_locked(c, j);
        pthread_cond_signal(&c->qcv);
        pthread_mutex_unlock(&c->mtx);
        return AIP_SUBMIT_QUEUED;
    }
    j->state = JS_RUNNING;
    pthread_mutex_unlock(&c->mtx);

    run_job(j);

    pthread_mutex_lock(&c->mtx);
    job_complete_bookkeeping_locked(c, j);
    pthread_mutex_unlock(&c->mtx);
    return AIP_SUBMIT_DONE;
}

static void *qm_worker(void *arg)
{
    aip_core_t *c = arg;
    pthread_mutex_lock(&c->mtx);
    for (;;) {
        while (!c->stopping && !c->qhead && !shadow_ready_locked(c)) pthread_cond_wait(&c->qcv, &c->mtx);
        if (c->stopping) break;
        if (!c->qhead) {            /* no request waiting: shadow frames */
            shadow_slice_locked(c);
            continue;
        }
        aip_job_t *j = c->qhead;
        c->qhead = j->qnext;
        c->qdepth--;
        j->state = JS_RUNNING;
        j->queue_ns = aip_now_ns() - j->enq_ns;
        pthread_mutex_unlock(&c->mtx);

        run_job(j);

        pthread_mutex_lock(&c->mtx);
        job_complete_bookkeeping_locked(c, j);
        pthread_mutex_unlock(&c->mtx);
        j->complete(j);              /* transport replies and frees the job */
        pthread_mutex_lock(&c->mtx);
        shadow_slice_locked(c);      /* frames that waited behind it, a slice at most */
    }
    pthread_mutex_unlock(&c->mtx);
    return NULL;
}

int aip_core_cancel(aip_core_t *c, uint64_t key, int reason)
{
    aip_job_t *done = NULL;
    int found = 0;
    pthread_mutex_lock(&c->mtx);
    for (aip_job_t *j = c->active; j; j = j->anext) {
        if (j->key != key) continue;
        found = 1;
        if (j->state == JS_QUEUED) {
            for (aip_job_t **pp = &c->qhead; *pp; pp = &(*pp)->qnext)
                if (*pp == j) { *pp = j->qnext; c->qdepth--; break; }
            j->queue_ns = aip_now_ns() - j->enq_ns;
            j->result = reason == AIP_STOP_DEADLINE ? SCOREAI_ETIMEOUT : SCOREAI_ECANCEL;
            aip_platform_trace(AIP_TR_CANCEL, j->session_id, (uint32_t)reason);
            job_complete_bookkeeping_locked(c, j);
            done = j;
        } else {
            atomic_store(&j->cancel, reason);
            if (j->sess && j->sess->model->be->interrupt)
                j->sess->model->be->interrupt(j->sess->be_sess);
        }
        break;
    }
    pthread_mutex_unlock(&c->mtx);
    if (done) done->complete(done);
    return found;
}

int aip_core_cancel_session(aip_core_t *c, aip_conn_t *k, uint32_t session_id)
{
    uint64_t key = 0;
    int rc = SCOREAI_ENOMODEL;
    pthread_mutex_lock(&c->mtx);
    aip_session_t *s = find_session_locked(c, session_id);
    if (s && s->conn != k) {
        rc = SCOREAI_EDENIED;
    } else if (s) {
        for (aip_job_t *j = c->active; j; j = j->anext)
            if (j->sess == s) { key = j->key; rc = SCOREAI_EOK; break; }
    }
    pthread_mutex_unlock(&c->mtx);
    if (rc == SCOREAI_EOK) aip_core_cancel(c, key, AIP_STOP_CANCEL);
    return rc;
}

/* ---------------------------------------------------------------- */
/* status, metrics, lifecycle                                        */
/* ---------------------------------------------------------------- */

void aip_core_count_denial(aip_core_t *c)
{
    pthread_mutex_lock(&c->mtx);
    c->denials++;
    pthread_mutex_unlock(&c->mtx);
}

void aip_core_hello(aip_core_t *c, aip_msg_hello_t *h, const aip_client_id_t *id)
{
    (void)c;
    char cv[sizeof(h->client_version) + 1];
    aip_field(cv, sizeof(cv), h->client_version, sizeof(h->client_version));
    uint32_t cp = h->client_proto;
    memset(h->server_version, 0, sizeof(h->server_version));
    aip_strlcpy(h->server_version, SCOREAI_VERSION_STRING, sizeof(h->server_version));
    h->server_proto = AIP_PROTO_VERSION;
    h->server_pid = (int32_t)getpid();
    h->result = SCOREAI_EOK;
    if (cp != AIP_PROTO_VERSION) {
        h->result = SCOREAI_EVERSION;
        aip_log("client pid %d (library %s) speaks protocol %u, this service (%s) speaks %u: refused",
                id ? (int)id->pid : -1, cv[0] ? cv : "?", cp, SCOREAI_VERSION_STRING, AIP_PROTO_VERSION);
    }
}

void aip_core_status(aip_core_t *c, aip_msg_status_t *st)
{
    memset(st, 0, sizeof(*st));
    st->proto_version = AIP_PROTO_VERSION;
    st->server_pid = (int32_t)getpid();
    pthread_mutex_lock(&c->mtx);
    for (aip_model_t *m = c->models; m; m = m->next) st->models_loaded++;
    for (aip_session_t *s = c->sessions; s; s = s->next) st->sessions++;
    for (aip_conn_t *k = c->conns; k; k = k->next) if (!k->closed) st->connections++;
    st->qm_queue_depth = c->qdepth;
    st->qm_workers = (uint32_t)c->n_workers;
    st->dev_mode = (uint32_t)c->cfg.dev_mode;
    st->uptime_ns = aip_now_ns() - c->t_start;
    st->supervised = (uint32_t)c->supervised;
    st->restarts = c->restarts;
    st->invokes = c->invokes;
    st->ok = c->ok;
    st->timeouts = c->timeouts;
    st->partials = c->partials;
    st->cancels = c->cancels;
    st->denials = c->denials;
    st->errors = c->errors;
    aip_strlcpy(st->last_crash, c->last_crash, sizeof(st->last_crash));
    aip_strlcpy(st->qm_sched, c->qm_desc, sizeof(st->qm_sched));
    aip_strlcpy(st->safety_gate, c->safety_gate, sizeof(st->safety_gate));
    st->abilities_locked = c->abilities_locked;
    pthread_mutex_unlock(&c->mtx);
    aip_strlcpy(st->version, SCOREAI_VERSION_STRING, sizeof(st->version));
    aip_strlcpy(st->os, aip_platform_os(), sizeof(st->os));
    aip_backend_list(st->backends, sizeof(st->backends));
    st->result = SCOREAI_EOK;
}

int aip_core_model_stats(aip_core_t *c, aip_msg_model_stats_t *st)
{
    uint32_t idx = st->index;
    pthread_mutex_lock(&c->mtx);
    uint32_t n = 0;
    aip_model_t *hit = NULL;
    for (aip_model_t *m = c->models; m; m = m->next) {
        if (n == idx) hit = m;
        n++;
    }
    st->count = n;
    if (!hit) {
        pthread_mutex_unlock(&c->mtx);
        return SCOREAI_ENOMODEL;
    }
    aip_strlcpy(st->name, hit->name, sizeof(st->name));
    aip_strlcpy(st->version, hit->version, sizeof(st->version));
    aip_strlcpy(st->runtime, hit->runtime, sizeof(st->runtime));
    st->domain = (uint32_t)hit->domain;
    st->sessions = 0;
    st->busy = 0;
    for (aip_session_t *s = c->sessions; s; s = s->next)
        if (s->model == hit) { st->sessions++; if (s->busy) st->busy++; }
    st->model_bytes = hit->be->model_bytes ? hit->be->model_bytes(hit->be_model) : 0;
    st->cpu_ns = hit->cpu_ns;
    st->last_prio = hit->last_prio;
    st->last_client_prio = hit->last_client_prio;
    st->monitored = hit->mon != NULL;
    st->mon_enforce = (uint32_t)hit->mon_enforce;
    st->mon_checked = hit->mon_checked;
    st->mon_bounds = hit->mon_bounds;
    st->mon_novel = hit->mon_novel;
    st->mon_refused = hit->mon_refused;
    aip_strlcpy(st->mon_last, hit->mon_last, sizeof(st->mon_last));
    aip_metrics_snapshot(&hit->metrics, &st->invokes, &st->ok, &st->timeouts, &st->partials,
                         &st->cancels, &st->errors, &st->p50_ns, &st->p99_ns, &st->max_ns,
                         &st->last_ns);
    pthread_mutex_unlock(&c->mtx);
    return SCOREAI_EOK;
}

/* ---- timing admission -------------------------------------------------
 * The deployment config may give a model a time budget (budget_us). When a
 * version of it is activated, the service first measures it on this
 * computer: a few warm-up runs, then up to ADMIT_RUNS timed runs (stopping
 * after ADMIT_NS, never fewer than ADMIT_MIN) on a zero input of the size the
 * manifest declares, in the calling thread and outside the core lock. If the
 * p99 run time is over the budget, activation is refused with
 * BUDGET_EXCEEDED and the active version stays. Budgets belong to the
 * integrator, like domains (the S-CORE draft keeps them out of the package),
 * and a budget only means something on the computer it is measured on: the
 * same model can pass on one ECU and fail on a slower one. */
#define ADMIT_WARMUP 3
#define ADMIT_RUNS   300
#define ADMIT_MIN    20
#define ADMIT_NS     1000000000ull

static int cmp_u64(const void *a, const void *b)
{
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return x < y ? -1 : x > y;
}

static void fmt_dur(char *o, size_t n, uint64_t ns)
{
    if (ns > 999000000000ull) ns = 999000000000ull;     /* keeps the text short */
    if (ns >= 10000000ull) snprintf(o, n, "%.0f ms", (double)ns / 1e6);
    else if (ns >= 1000000ull) snprintf(o, n, "%.1f ms", (double)ns / 1e6);
    else snprintf(o, n, "%.0f us", (double)ns / 1e3);
}

static int admit(aip_core_t *c, const char *name, const char *version, const deploy_rule_t *rule,
                 char *detail, size_t dlen)
{
    aip_resolved_t res;
    int pe = aip_pkg_read_verified(c->store, name, version, &res);
    if (pe != AIP_PKGE_OK) return pe;            /* activation reports the same */
    size_t in_len = res.man.n_inputs == 1 ? aip_tensor_bytes(&res.man.inputs[0]) : 0;
    size_t out_cap = res.man.n_outputs == 1 ? aip_tensor_bytes(&res.man.outputs[0]) : 0;
    if (!out_cap) out_cap = SCOREAI_INLINE_MAX;
    void *bm = NULL, *sess = NULL;
    uint8_t *in = NULL, *out = NULL;
    uint64_t *t = NULL;
    aip_monitor_t *mon = NULL;          /* timed with the model, as every request runs */
    aip_monitor_state_t *mst = NULL;
    int n = 0, failed = 0;
    if (!in_len || in_len > SCOREAI_INLINE_MAX) {
        /* fail closed: a budget the integrator set but we cannot check */
        snprintf(detail, dlen, "refused: its input size is not fixed, so the budget cannot be checked");
        pe = AIP_PKGE_BUDGET_EXCEEDED;
        goto out;
    }
    in = calloc(1, in_len);
    out = malloc(out_cap);
    t = malloc(ADMIT_RUNS * sizeof(uint64_t));
    if (!in || !out || !t || res.backend->model_load(res.blob, res.blob_len, rule->params, &bm) != 0 ||
        res.backend->session_create(bm, &sess) != 0) {
        snprintf(detail, dlen, "timing admission could not run the model");
        pe = AIP_PKGE_RUNTIME_INCOMPATIBLE;
        goto out;
    }
    if (res.monitor && (in_len % 4 || aip_monitor_load(res.monitor, res.monitor_len, (uint32_t)(in_len / 4), &mon) ||
                        !(mst = aip_monitor_state_new(mon)))) {
        snprintf(detail, dlen, "timing admission could not load the domain monitor");
        pe = AIP_PKGE_INVALID_PACKAGE;
        goto out;
    }
    atomic_int stop = AIP_STOP_NONE;
    uint64_t t_start = 0;
    for (int i = 0; i < ADMIT_WARMUP + ADMIT_RUNS; i++) {
        aip_invoke_ctx_t ctx = { in, in_len, out, out_cap, 0, 0, 0, &stop, 0 };
        uint64_t a = aip_now_ns();
        if (mst) {
            aip_monitor_result_t mr;
            const void *copy = NULL;
            if (aip_monitor_check(mon, mst, in, in_len, &mr, &copy) == 0) ctx.in = copy;
        }
        if (res.backend->invoke(sess, &ctx) != 0) failed++;
        uint64_t b = aip_now_ns();
        if (i < ADMIT_WARMUP) { t_start = b; continue; }
        t[n++] = b - a;
        if (n < ADMIT_MIN) continue;
        if (b - t_start >= ADMIT_NS) break;
        if (n == ADMIT_MIN) {           /* clearly over: the median already is */
            uint64_t tmp[ADMIT_MIN];
            memcpy(tmp, t, sizeof(tmp));
            qsort(tmp, ADMIT_MIN, sizeof(uint64_t), cmp_u64);
            if (tmp[ADMIT_MIN / 2] > (uint64_t)rule->budget_us * 1000ull) break;
        }
    }
    if (failed) {
        snprintf(detail, dlen, "timing admission: %d of %d runs failed", failed, ADMIT_WARMUP + n);
        pe = AIP_PKGE_RUNTIME_INCOMPATIBLE;
        goto out;
    }
    qsort(t, (size_t)n, sizeof(uint64_t), cmp_u64);
    uint64_t p99 = t[(size_t)((n * 99 + 99) / 100) - 1], p50 = t[n / 2];
    char s99[16], s50[16], sb[16];
    fmt_dur(s99, sizeof(s99), p99);
    fmt_dur(s50, sizeof(s50), p50);
    fmt_dur(sb, sizeof(sb), (uint64_t)rule->budget_us * 1000ull);
    int ok = p99 <= (uint64_t)rule->budget_us * 1000ull;
    if (snprintf(detail, dlen, "%s: p99 %s %s the %s budget; p50 %s, %d runs%s", ok ? "admitted" : "refused",
                 s99, ok ? "within" : "over", sb, s50, n, mon ? ", model + monitor" : "") < 0)
        detail[0] = '\0';
    pe = ok ? AIP_PKGE_OK : AIP_PKGE_BUDGET_EXCEEDED;
out:
    aip_monitor_state_free(mst);
    aip_monitor_free(mon);
    if (sess) res.backend->session_destroy(sess);
    if (bm) res.backend->model_unload(bm);
    free(in);
    free(out);
    free(t);
    aip_pkg_resolved_free(&res);
    aip_log("timing admission %s %s: %s", name, version, detail);
    pthread_mutex_lock(&c->adm_mtx);
    snprintf(c->last_admission, sizeof(c->last_admission), "%s %s %s", name, version, detail);
    pthread_mutex_unlock(&c->adm_mtx);
    return pe;
}

void aip_core_last_admission(aip_core_t *c, char *out, size_t len)
{
    pthread_mutex_lock(&c->adm_mtx);
    aip_strlcpy(out, c->last_admission, len);
    pthread_mutex_unlock(&c->adm_mtx);
}

/* ---- shadow mode: the lifecycle side ---- */

static size_t out_bytes_of(const aip_resolved_t *r)
{
    return r->man.n_outputs == 1 ? aip_tensor_bytes(&r->man.outputs[0]) : 0;
}

/* Start: load the version as a shadow of the active one. */
static int shadow_start(aip_core_t *c, const char *name, const char *version, char *detail, size_t dlen)
{
    if (c->n_workers <= 0) {
        snprintf(detail, dlen, "refused: the service has no QM worker to run a shadow on");
        return AIP_PKGE_INVALID_ARGUMENT;
    }
    char act[AIP_VER_MAX] = "";
    if (aip_pkg_resolve_light(c->store, name, "*", act) != AIP_PKGE_OK || !act[0]) {
        snprintf(detail, dlen, "refused: %s has no active version to compare with", name);
        return AIP_PKGE_NO_ACTIVE_VERSION;
    }
    if (strcmp(act, version) == 0) {
        snprintf(detail, dlen, "refused: %s %s is the active version", name, version);
        return AIP_PKGE_INVALID_ARGUMENT;
    }
    aip_resolved_t cand, cur;
    int pe = aip_pkg_read_verified(c->store, name, version, &cand);
    if (pe != AIP_PKGE_OK) return pe;
    pe = aip_pkg_read_verified(c->store, name, act, &cur);
    if (pe != AIP_PKGE_OK) {
        aip_pkg_resolved_free(&cand);
        return pe;
    }
    size_t cin = cand.man.n_inputs == 1 ? aip_tensor_bytes(&cand.man.inputs[0]) : 0;
    size_t ain = cur.man.n_inputs == 1 ? aip_tensor_bytes(&cur.man.inputs[0]) : 0;
    size_t cout = out_bytes_of(&cand), aout = out_bytes_of(&cur);
    int same_shape = cand.man.n_inputs == cur.man.n_inputs && cand.man.n_outputs == cur.man.n_outputs &&
                     cin == ain && cout == aout;
    int classes = cand.man.n_outputs == 1 && strcmp(cand.man.outputs[0].dtype, "float32") == 0 && cout >= 8 &&
                  cout % 4 == 0 && cout / 4 <= SHADOW_CLASSES ? (int)(cout / 4) : 0;
    aip_pkg_resolved_free(&cur);
    if (!same_shape) {
        aip_pkg_resolved_free(&cand);
        snprintf(detail, dlen, "refused: %s %s takes or gives other sizes than the active %s", name, version, act);
        return AIP_PKGE_INVALID_ARGUMENT;
    }
    const deploy_rule_t *rule = rule_for(c, name);
    shadow_res_t r = { cand.backend, NULL, NULL, calloc(SHADOW_SLOTS, sizeof(shadow_frame_t)), malloc(SHADOW_IO_MAX) };
    if (!r.ring || !r.out || r.be->model_load(cand.blob, cand.blob_len, rule ? rule->params : "", &r.be_model) != 0 ||
        r.be->session_create(r.be_model, &r.be_sess) != 0) {
        aip_pkg_resolved_free(&cand);
        shadow_free(r);
        snprintf(detail, dlen, "refused: the shadow could not load %s %s", name, version);
        return AIP_PKGE_RUNTIME_INCOMPATIBLE;
    }
    aip_pkg_resolved_free(&cand);

    pthread_mutex_lock(&c->mtx);
    aip_shadow_t *sh = shadow_find_locked(c, name);
    for (int i = 0; !sh && i < AIP_SHADOW_MAX; i++)
        if (!c->shadows[i].used) sh = &c->shadows[i];
    for (int i = 0; !sh && i < AIP_SHADOW_MAX; i++)         /* reuse a finished record */
        if (!c->shadows[i].watching && !c->shadows[i].busy) sh = &c->shadows[i];
    if (!sh) {
        pthread_mutex_unlock(&c->mtx);
        shadow_free(r);
        snprintf(detail, dlen, "refused: %d shadows already run; stop one first", AIP_SHADOW_MAX);
        return AIP_PKGE_INVALID_ARGUMENT;
    }
    for (int tries = 0; sh->busy && tries < 2000; tries++) {    /* a frame of the old one is running */
        atomic_store(&sh->stop, AIP_STOP_CANCEL);
        pthread_mutex_unlock(&c->mtx);
        struct timespec ts = { 0, 500000 };                     /* 0.5 ms; the run stops at its next layer */
        nanosleep(&ts, NULL);
        pthread_mutex_lock(&c->mtx);
    }
    if (sh->busy) {
        pthread_mutex_unlock(&c->mtx);
        shadow_free(r);
        snprintf(detail, dlen, "refused: the previous shadow of %s did not stop", name);
        return AIP_PKGE_INVALID_ARGUMENT;
    }
    shadow_res_t old = shadow_take_locked(sh);
    memset(sh, 0, sizeof(*sh));
    sh->used = sh->watching = 1;
    aip_strlcpy(sh->name, name, sizeof(sh->name));
    aip_strlcpy(sh->version, version, sizeof(sh->version));
    aip_strlcpy(sh->against, act, sizeof(sh->against));
    sh->be = r.be;
    sh->be_model = r.be_model;
    sh->be_sess = r.be_sess;
    sh->ring = r.ring;
    sh->out = r.out;
    sh->classes = classes;
    atomic_store(&sh->stop, AIP_STOP_NONE);
    pthread_mutex_unlock(&c->mtx);
    shadow_free(old);
    snprintf(detail, dlen, "watching: %s %s runs on copies of %s's requests and never answers", name, version, act);
    aip_log("shadow %s %s: watching the requests of %s (%s)", name, version, act,
            classes ? "compared by class" : "compared byte for byte");
    return AIP_PKGE_OK;
}

/* Stop watching; the record stays for the report and the activation rule. */
static void shadow_stop_locked(aip_shadow_t *sh, const char *why, shadow_res_t *out)
{
    sh->watching = 0;
    aip_strlcpy(sh->note, why, sizeof(sh->note));
    if (sh->busy) {
        sh->release = 1;            /* the worker running its frame frees it */
        atomic_store(&sh->stop, AIP_STOP_CANCEL);
        *out = (shadow_res_t){ 0 };
    } else {
        *out = shadow_take_locked(sh);
    }
}

static uint32_t shadow_p99_locked(const aip_shadow_t *sh)
{
    if (!sh->lat_n) return 0;
    uint64_t v[SHADOW_LAT_KEEP];
    for (int i = 0; i < sh->lat_n; i++) v[i] = sh->lat_us[i];
    qsort(v, (size_t)sh->lat_n, sizeof(v[0]), cmp_u64);
    return (uint32_t)v[(size_t)((sh->lat_n * 99 + 99) / 100) - 1];
}

static int shadow_op(aip_core_t *c, const char *name, const char *version, char *detail, size_t dlen)
{
    if (!name[0] || !version[0]) return AIP_PKGE_INVALID_ARGUMENT;
    if (version[0] != '?' && strcmp(version, "-") != 0) return shadow_start(c, name, version, detail, dlen);
    int pe = AIP_PKGE_OK;
    shadow_res_t r = { 0 };
    pthread_mutex_lock(&c->mtx);
    aip_shadow_t *sh = shadow_find_locked(c, name);
    if (!sh) {
        snprintf(detail, dlen, "no shadow has run for %s", name);
        pe = AIP_PKGE_NOT_FOUND;
    } else if (strcmp(version, "-") == 0) {
        if (sh->watching) shadow_stop_locked(sh, "stopped", &r);
        if (snprintf(detail, dlen, "stopped: %s %s compared on %llu frames", name, sh->version,
                     (unsigned long long)sh->n) < 0)
            detail[0] = '\0';
    } else if (version[1] == 'r') {
        int row = atoi(version + 2), k = sh->classes;
        if (row < 0 || row >= k) {
            pe = AIP_PKGE_INVALID_ARGUMENT;
        } else {
            size_t o = (size_t)snprintf(detail, dlen, "r=%d", row);
            for (int i = 0; i < k && o < dlen; i++)
                o += (size_t)snprintf(detail + o, dlen - o, " %u", sh->matrix[row][i]);
        }
    } else {
        if (snprintf(detail, dlen, "on=%d v=%s vs=%s n=%llu agree=%llu differ=%llu dropped=%llu err=%llu queued=%d "
                     "p99_us=%u k=%d dmax=%.2g", sh->watching, sh->version, sh->against, (unsigned long long)sh->n,
                     (unsigned long long)sh->agree, (unsigned long long)sh->differ, (unsigned long long)sh->dropped,
                     (unsigned long long)sh->errors, sh->count, shadow_p99_locked(sh), sh->classes,
                     (double)sh->max_diff) < 0)
            detail[0] = '\0';
    }
    pthread_mutex_unlock(&c->mtx);
    shadow_free(r);
    return pe;
}

/* A rule's shadow_frames=N: a version other than the active one is activated
 * only after it ran in shadow beside the active one on N frames. The first
 * version, and a rollback, are never held back. */
static int shadow_gate(aip_core_t *c, const char *name, const char *version, long frames, char *detail, size_t dlen)
{
    char act[AIP_VER_MAX] = "";
    if (aip_pkg_resolve_light(c->store, name, "*", act) != AIP_PKGE_OK || !act[0] || !strcmp(act, version))
        return AIP_PKGE_OK;
    int pe = AIP_PKGE_OK;
    pthread_mutex_lock(&c->mtx);
    aip_shadow_t *sh = shadow_find_locked(c, name);
    if (!sh || strcmp(sh->version, version) != 0 || strcmp(sh->against, act) != 0) {
        if (snprintf(detail, dlen, "refused: %s has not run in shadow beside %s; its rule asks for %ld frames",
                     version, act, frames) < 0)
            detail[0] = '\0';
        pe = AIP_PKGE_SHADOW_PENDING;
    } else if (sh->n < (uint64_t)frames) {
        if (snprintf(detail, dlen, "refused: it has run in shadow on %llu of the %ld frames its rule asks for",
                     (unsigned long long)sh->n, frames) < 0)
            detail[0] = '\0';
        pe = AIP_PKGE_SHADOW_PENDING;
    }
    pthread_mutex_unlock(&c->mtx);
    return pe;
}

size_t aip_core_shadow_text(aip_core_t *c, char *out, size_t len)
{
    size_t o = 0;
    if (len) out[0] = '\0';
    pthread_mutex_lock(&c->mtx);
    for (int i = 0; i < AIP_SHADOW_MAX && o < len; i++) {
        const aip_shadow_t *sh = &c->shadows[i];
        if (!sh->used) continue;
        double pct = sh->n ? 100.0 * (double)sh->agree / (double)sh->n : 0.0;
        int w = snprintf(out + o, len - o, "%s %s beside %s: %llu frames, %.1f%% agree, %llu dropped, p99 %u us, %s\n",
                         sh->name, sh->version, sh->against, (unsigned long long)sh->n, pct,
                         (unsigned long long)sh->dropped, shadow_p99_locked(sh),
                         sh->watching ? "watching" : (sh->note[0] ? sh->note : "stopped"));
        if (w < 0) break;
        o += (size_t)w;
    }
    pthread_mutex_unlock(&c->mtx);
    return o < len ? o : len;
}

int aip_core_pkg(aip_core_t *c, aip_msg_pkg_t *m)
{
    char path[AIP_PATH_MAX], name[AIP_NAME_MAX], version[AIP_VER_MAX];
    aip_field(path, sizeof(path), m->path, sizeof(m->path));
    aip_field(name, sizeof(name), m->name, sizeof(m->name));
    aip_field(version, sizeof(version), m->version, sizeof(m->version));
    m->out_name[0] = m->out_version[0] = m->detail[0] = '\0';
    int pe;
    switch (m->op) {
    case AIP_PKG_REGISTER:
        pe = aip_pkg_register(c->store, path, m->out_name, m->out_version);
        break;
    case AIP_PKG_VERIFY:
        pe = aip_pkg_verify(c->store, name, version);
        if (pe == AIP_PKGE_SIGNATURE_INVALID) {   /* the two causes need different fixes */
            int nk = aip_pkg_trusted_keys(c->store);
            const char *dir = aip_pkg_trust_dir(c->store);
            if (nk == 0) {
                if (snprintf(m->detail, sizeof(m->detail), "no trusted key in %s; start score-aip with "
                             "-K <dir of the signer's .pub>", dir) < 0) m->detail[0] = '\0';
            } else if (snprintf(m->detail, sizeof(m->detail), "its signature does not check out against "
                                "the %d trusted key%s in %s", nk, nk == 1 ? "" : "s", dir) < 0) {
                m->detail[0] = '\0';
            }
        }
        break;
    case AIP_PKG_ACTIVATE: {
        const deploy_rule_t *rule = rule_for(c, name);
        const aip_backend_t *rt = aip_pkg_runtime(c->store, name, version);
        pe = AIP_PKGE_OK;
        if (rule && rule->domain == AIP_DOMAIN_SAFETY && rt && rt->qm_only) {
            /* refused now, not when a client first loads it; the active version stays */
            snprintf(m->detail, sizeof(m->detail),
                     "refused: %s is for QM workloads; the deployment config puts it in the safety domain",
                     rt->id);
            pe = AIP_PKGE_RUNTIME_INCOMPATIBLE;
        } else if (rule && rule->shadow_frames > 0) {
            pe = shadow_gate(c, name, version, rule->shadow_frames, m->detail, sizeof(m->detail));
        }
        if (pe == AIP_PKGE_OK && rule && rule->budget_us > 0)
            pe = admit(c, name, version, rule, m->detail, sizeof(m->detail));
        if (pe == AIP_PKGE_OK) pe = aip_pkg_activate(c->store, name, version);
        if (pe == AIP_PKGE_OK) {
            /* the shadow of this version has nothing left to watch */
            shadow_res_t r = { 0 };
            pthread_mutex_lock(&c->mtx);
            aip_shadow_t *sh = shadow_find_locked(c, name);
            if (sh && sh->watching && strcmp(sh->version, version) == 0) shadow_stop_locked(sh, "activated", &r);
            pthread_mutex_unlock(&c->mtx);
            shadow_free(r);
        }
        break;
    }
    case AIP_PKG_ROLLBACK:
        pe = aip_pkg_rollback(c->store, name, m->out_version);
        break;
    case AIP_PKG_APPROVE:
        pe = aip_pkg_approve(c->store, name, version);
        break;
    case AIP_PKG_SHADOW:
        pe = shadow_op(c, name, version, m->detail, sizeof(m->detail));
        break;
    case AIP_PKG_REMOVE: {
        uint64_t freed = 0;
        pe = aip_pkg_remove(c->store, name, version, &freed);
        if (pe == AIP_PKGE_VERSION_IN_USE) {
            char act[AIP_VER_MAX] = "";
            int active = aip_pkg_resolve_light(c->store, name, "*", act) == AIP_PKGE_OK &&
                         strcmp(act, version) == 0;
            snprintf(m->detail, sizeof(m->detail), "refused: %s",
                     active ? "it is the active version" : "a rollback would select it");
        } else if (pe == AIP_PKGE_OK) {
            /* the reply says what the space came to: the reason to remove */
            if (freed >= 1048576)
                snprintf(m->detail, sizeof(m->detail), "freed %.1f MiB", (double)freed / 1048576.0);
            else
                snprintf(m->detail, sizeof(m->detail), "freed %.1f KiB", (double)freed / 1024.0);
            aip_log("package %s %s removed from the store (%s)", name, version, m->detail);
        }
        break;
    }
    default:
        m->pkg_error = AIP_PKGE_INVALID_ARGUMENT;
        return SCOREAI_EINVAL;
    }
    if (m->op != AIP_PKG_REGISTER) {
        aip_strlcpy(m->out_name, name, sizeof(m->out_name));
        if (m->op != AIP_PKG_ROLLBACK) aip_strlcpy(m->out_version, version, sizeof(m->out_version));
    }
    m->pkg_error = pe;
    AIP_DEBUG("pkg op %u %s %s -> %s", m->op, m->out_name, m->out_version, aip_pkg_errname(pe));
    return pe == AIP_PKGE_OK ? SCOREAI_EOK : SCOREAI_EVERIFY;
}

int aip_core_pkg_list(aip_core_t *c, aip_msg_pkg_list_t *m)
{
    return aip_pkg_list(c->store, m->index, m) == 0 ? SCOREAI_EOK : SCOREAI_ENOMODEL;
}

/* Alive supervision (core/aip_heartbeat.c): can the core's lock be taken
 * right now? Never waits. */
int aip_core_lock_probe(aip_core_t *c)
{
    if (pthread_mutex_trylock(&c->mtx) != 0) return 0;
    pthread_mutex_unlock(&c->mtx);
    return 1;
}
