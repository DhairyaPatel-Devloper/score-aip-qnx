/*
 * aip_pkg.c - AI Model Package store and lifecycle (S-CORE ai_platform PR #19)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "aip_monitor.h"
#include "aip_pkg.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "aip_sha256.h"
#include "aip_util.h"
#include "monocypher-ed25519.h"

#define JSMN_STATIC
#define JSMN_STRICT
#include "jsmn.h"

#define MAX_KEYS 16

struct aip_pkg_store {
    pthread_mutex_t mtx;
    char store[512];
    char trust[512];
    uint8_t keys[MAX_KEYS][32];
    char key_ids[MAX_KEYS][20];
    int n_keys;
};

const char *aip_pkg_errname(int e)
{
    static const char *n[] = {
        "OK", "INVALID_PACKAGE", "IDENTITY_CONFLICT", "STORAGE_ERROR", "NOT_FOUND",
        "SIGNATURE_INVALID", "HASH_MISMATCH", "RUNTIME_INCOMPATIBLE", "NOT_VERIFIED",
        "NO_ROLLBACK_TARGET", "ROLLBACK_FORBIDDEN", "NO_ACTIVE_VERSION",
        "VERSION_UNSATISFIED", "INVALID_ARGUMENT", "BUDGET_EXCEEDED", "VERSION_IN_USE", "SHADOW_PENDING"
    };
    return (e >= 0 && e < (int)(sizeof(n) / sizeof(n[0]))) ? n[e] : "UNKNOWN";
}

/* ------------------------------------------------------------------ */
/* SemVer                                                              */
/* ------------------------------------------------------------------ */

static int parse_num(const char **p, int *out)
{
    const char *s = *p;
    if (*s < '0' || *s > '9') return -1;
    if (*s == '0' && s[1] >= '0' && s[1] <= '9') return -1;   /* no leading zeros */
    long v = 0;
    while (*s >= '0' && *s <= '9') {
        v = v * 10 + (*s - '0');
        if (v > 1000000000L) return -1;
        s++;
    }
    *out = (int)v;
    *p = s;
    return 0;
}

static int ident_ok(const char *s, size_t n, int numeric_rule)
{
    if (n == 0) return 0;
    int all_digits = 1;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        int ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
                 (c >= 'A' && c <= 'Z') || c == '-';
        if (!ok) return 0;
        if (c < '0' || c > '9') all_digits = 0;
    }
    if (numeric_rule && all_digits && n > 1 && s[0] == '0') return 0;
    return 1;
}

int aip_semver_parse(const char *s, aip_semver_t *v)
{
    memset(v, 0, sizeof(*v));
    if (!s) return -1;
    const char *p = s;
    if (parse_num(&p, &v->major) || *p++ != '.') return -1;
    if (parse_num(&p, &v->minor) || *p++ != '.') return -1;
    if (parse_num(&p, &v->patch)) return -1;
    if (*p == '-') {
        p++;
        const char *start = p;
        while (*p && *p != '+') p++;
        size_t n = (size_t)(p - start);
        if (n == 0 || n >= sizeof(v->pre)) return -1;
        /* each dot-separated identifier */
        const char *seg = start;
        for (const char *c = start; c <= p; c++) {
            if (c == p || *c == '.') {
                if (!ident_ok(seg, (size_t)(c - seg), 1)) return -1;
                seg = c + 1;
            }
        }
        memcpy(v->pre, start, n);
        v->pre[n] = '\0';
    }
    if (*p == '+') {
        p++;
        const char *seg = p;
        const char *end = p + strlen(p);
        if (end == p) return -1;
        for (const char *c = p; c <= end; c++) {
            if (c == end || *c == '.') {
                if (!ident_ok(seg, (size_t)(c - seg), 0)) return -1;
                seg = c + 1;
            }
        }
        p = end;
    }
    return *p == '\0' ? 0 : -1;
}

static int cmp_pre(const char *a, const char *b)
{
    if (!*a && !*b) return 0;
    if (!*a) return 1;          /* release > prerelease */
    if (!*b) return -1;
    while (*a || *b) {
        if (!*a) return -1;     /* fewer identifiers sort first */
        if (!*b) return 1;
        const char *ea = strchr(a, '.'), *eb = strchr(b, '.');
        size_t na = ea ? (size_t)(ea - a) : strlen(a);
        size_t nb = eb ? (size_t)(eb - b) : strlen(b);
        int da = 1, db = 1;
        for (size_t i = 0; i < na; i++) if (a[i] < '0' || a[i] > '9') da = 0;
        for (size_t i = 0; i < nb; i++) if (b[i] < '0' || b[i] > '9') db = 0;
        int c;
        if (da && db) c = (na != nb) ? (na < nb ? -1 : 1) : strncmp(a, b, na);
        else if (da) c = -1;
        else if (db) c = 1;
        else {
            size_t m = na < nb ? na : nb;
            c = strncmp(a, b, m);
            if (c == 0 && na != nb) c = na < nb ? -1 : 1;
        }
        if (c) return c < 0 ? -1 : 1;
        a += na; b += nb;
        if (*a == '.') a++;
        if (*b == '.') b++;
    }
    return 0;
}

int aip_semver_cmp(const aip_semver_t *a, const aip_semver_t *b)
{
    if (a->major != b->major) return a->major < b->major ? -1 : 1;
    if (a->minor != b->minor) return a->minor < b->minor ? -1 : 1;
    if (a->patch != b->patch) return a->patch < b->patch ? -1 : 1;
    return cmp_pre(a->pre, b->pre);
}

int aip_semver_cmp_str(const char *a, const char *b)
{
    aip_semver_t x, y;
    int ia = aip_semver_parse(a, &x), ib = aip_semver_parse(b, &y);
    if (ia && ib) return strcmp(a, b);
    if (ia) return -1;
    if (ib) return 1;
    return aip_semver_cmp(&x, &y);
}

int aip_constraint_ok(const char *c, const char *version)
{
    aip_semver_t v, w;
    if (aip_semver_parse(version, &v)) return 0;
    if (!c || !*c || strcmp(c, "*") == 0) return 1;
    if (c[0] == '>' && c[1] == '=') {
        if (aip_semver_parse(c + 2, &w)) return -1;
        return aip_semver_cmp(&v, &w) >= 0;
    }
    if (c[0] == '=') {
        if (aip_semver_parse(c + 1, &w)) return -1;
        return aip_semver_cmp(&v, &w) == 0;
    }
    if (c[0] == '^') {
        if (aip_semver_parse(c + 1, &w)) return -1;
        return v.major == w.major && aip_semver_cmp(&v, &w) >= 0;
    }
    if (aip_semver_parse(c, &w) == 0) return aip_semver_cmp(&v, &w) == 0;
    return -1;
}

int aip_name_ok(const char *n)
{
    if (!n || !(*n >= 'a' && *n <= 'z')) return 0;
    size_t len = 0;
    for (const char *c = n; *c; c++, len++) {
        int ok = (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') ||
                 *c == '.' || *c == '_' || *c == '-';
        if (!ok) return 0;
    }
    return len < AIP_NAME_MAX;
}

static int sha_tag_ok(const char *s)
{
    if (strncmp(s, "sha256:", 7) != 0 || strlen(s) != 71) return 0;
    for (int i = 7; i < 71; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return 0;
    }
    return 1;
}

/* ------------------------------------------------------------------ */
/* Manifest parsing (jsmn)                                              */
/* ------------------------------------------------------------------ */

typedef struct {
    const char *js;
    jsmntok_t  *t;
    int         n;
} jctx_t;

static int jskip(const jctx_t *c, int i)
{
    if (i >= c->n) return c->n;
    const jsmntok_t *t = &c->t[i];
    int j = i + 1;
    if (t->type == JSMN_OBJECT) {
        for (int k = 0; k < t->size && j < c->n; k++) {
            j++;                 /* key */
            j = jskip(c, j);     /* value */
        }
    } else if (t->type == JSMN_ARRAY) {
        for (int k = 0; k < t->size && j < c->n; k++) j = jskip(c, j);
    }
    return j;
}

/* Copy a JSON string token, resolving simple escapes. -1 on overflow or \u. */
static int jstr(const jctx_t *c, int i, char *out, size_t cap)
{
    if (i >= c->n || c->t[i].type != JSMN_STRING) return -1;
    const char *s = c->js + c->t[i].start, *e = c->js + c->t[i].end;
    size_t o = 0;
    while (s < e) {
        char ch = *s++;
        if (ch == '\\') {
            if (s >= e) return -1;
            char x = *s++;
            switch (x) {
            case '"': ch = '"'; break;
            case '\\': ch = '\\'; break;
            case '/': ch = '/'; break;
            case 'n': ch = '\n'; break;
            case 't': ch = '\t'; break;
            case 'r': ch = '\r'; break;
            default: return -1;
            }
        } else if ((unsigned char)ch < 0x20) {
            return -1;
        }
        if (o + 1 >= cap) return -1;
        out[o++] = ch;
    }
    out[o] = '\0';
    return 0;
}

static int jeq(const jctx_t *c, int i, const char *s)
{
    const jsmntok_t *t = &c->t[i];
    size_t n = (size_t)(t->end - t->start);
    return t->type == JSMN_STRING && strlen(s) == n && memcmp(c->js + t->start, s, n) == 0;
}

static int parse_tensor(const jctx_t *c, int i, aip_tensor_t *t)
{
    if (c->t[i].type != JSMN_OBJECT) return -1;
    int seen = 0, j = i + 1;
    for (int k = 0; k < c->t[i].size; k++) {
        int key = j, val = j + 1;
        if (val >= c->n) return -1;
        if (jeq(c, key, "name")) {
            if (seen & 1 || jstr(c, val, t->name, sizeof(t->name)) || !t->name[0]) return -1;
            seen |= 1;
        } else if (jeq(c, key, "dtype")) {
            static const char *dt[] = { "float32", "float64", "float16", "int8", "uint8",
                                        "int32", "int64", "bool" };
            if (seen & 2 || jstr(c, val, t->dtype, sizeof(t->dtype))) return -1;
            int ok = 0;
            for (size_t d = 0; d < sizeof(dt) / sizeof(dt[0]); d++)
                if (strcmp(t->dtype, dt[d]) == 0) ok = 1;
            if (!ok) return -1;
            seen |= 2;
        } else if (jeq(c, key, "shape")) {
            if (seen & 4 || c->t[val].type != JSMN_ARRAY) return -1;
            if (c->t[val].size > AIP_PKG_MAX_DIMS) return -1;
            t->ndim = c->t[val].size;
            int e = val + 1;
            for (int d = 0; d < t->ndim; d++, e++) {
                const jsmntok_t *dt = &c->t[e];
                if (dt->type == JSMN_PRIMITIVE) {
                    const char *s = c->js + dt->start;
                    int n = dt->end - dt->start;
                    long v = 0;
                    if (n < 1 || n > 10 || s[0] == '0' || s[0] == '-') return -1;
                    for (int q = 0; q < n; q++) {
                        if (s[q] < '0' || s[q] > '9') return -1;
                        v = v * 10 + (s[q] - '0');
                    }
                    if (v < 1 || v > 0x7fffffffL) return -1;
                    t->dims[d] = v;
                } else if (dt->type == JSMN_STRING) {
                    char nm[64];
                    if (jstr(c, e, nm, sizeof(nm)) || !nm[0]) return -1;
                    if (!((nm[0] >= 'A' && nm[0] <= 'Z') || (nm[0] >= 'a' && nm[0] <= 'z') || nm[0] == '_'))
                        return -1;
                    for (char *q = nm; *q; q++)
                        if (!((*q >= 'A' && *q <= 'Z') || (*q >= 'a' && *q <= 'z') ||
                              (*q >= '0' && *q <= '9') || *q == '_'))
                            return -1;
                    t->dims[d] = -1;
                } else {
                    return -1;
                }
            }
            seen |= 4;
        } else {
            return -1;     /* additionalProperties: false */
        }
        j = jskip(c, val);
    }
    return seen == 7 ? 0 : -1;
}

static int parse_tensor_list(const jctx_t *c, int i, aip_tensor_t *out, int *count)
{
    if (c->t[i].type != JSMN_ARRAY || c->t[i].size < 1 || c->t[i].size > AIP_PKG_MAX_TENSORS)
        return -1;
    int j = i + 1;
    for (int k = 0; k < c->t[i].size; k++) {
        if (parse_tensor(c, j, &out[k])) return -1;
        j = jskip(c, j);
    }
    *count = c->t[i].size;
    return 0;
}

enum {
    F_NAME = 1 << 0, F_VERSION = 1 << 1, F_HASH = 1 << 2, F_FILES = 1 << 3,
    F_RUNTIME = 1 << 4, F_INTERFACE = 1 << 5, F_SAFETY = 1 << 6, F_SIGNATURE = 1 << 7,
    F_ROLLBACK = 1 << 8, F_BOM = 1 << 9, F_ALL = (1 << 10) - 1
};

static int parse_root(const jctx_t *c, aip_manifest_t *m)
{
    aip_semver_t sv;
    int seen = 0, j = 1;
    for (int k = 0; k < c->t[0].size; k++) {
        int key = j, val = j + 1;
        if (val >= c->n || c->t[key].type != JSMN_STRING) return -1;
#define ONCE(f) do { if (seen & (f)) return -1; seen |= (f); } while (0)
        if (jeq(c, key, "name")) {
            ONCE(F_NAME);
            if (jstr(c, val, m->name, sizeof(m->name)) || !aip_name_ok(m->name)) return -1;
        } else if (jeq(c, key, "version")) {
            ONCE(F_VERSION);
            if (jstr(c, val, m->version, sizeof(m->version)) || aip_semver_parse(m->version, &sv))
                return -1;
        } else if (jeq(c, key, "hash")) {
            ONCE(F_HASH);
            if (jstr(c, val, m->hash, sizeof(m->hash)) || !sha_tag_ok(m->hash)) return -1;
        } else if (jeq(c, key, "files")) {
            ONCE(F_FILES);
            if (c->t[val].type != JSMN_ARRAY || c->t[val].size < 1 ||
                c->t[val].size > AIP_PKG_MAX_FILES)
                return -1;
            int e = val + 1;
            for (int f = 0; f < c->t[val].size; f++) {
                if (c->t[e].type != JSMN_OBJECT) return -1;
                int fs = 0, q = e + 1;
                for (int a = 0; a < c->t[e].size; a++) {
                    int fk = q, fv = q + 1;
                    if (jeq(c, fk, "path")) {
                        if (fs & 1 || jstr(c, fv, m->files[f].path, sizeof(m->files[f].path)) ||
                            !aip_pkg_path_ok(m->files[f].path))
                            return -1;
                        fs |= 1;
                    } else if (jeq(c, fk, "hash")) {
                        if (fs & 2 || jstr(c, fv, m->files[f].hash, sizeof(m->files[f].hash)) ||
                            !sha_tag_ok(m->files[f].hash))
                            return -1;
                        fs |= 2;
                    } else {
                        return -1;
                    }
                    q = jskip(c, fv);
                }
                if (fs != 3) return -1;
                e = jskip(c, e);
            }
            m->n_files = c->t[val].size;
        } else if (jeq(c, key, "runtime")) {
            ONCE(F_RUNTIME);
            char rt[96];
            if (jstr(c, val, rt, sizeof(rt))) return -1;
            char *ge = strstr(rt, ">=");
            if (!ge || ge == rt) return -1;
            *ge = '\0';
            if (aip_strlcpy(m->runtime_id, rt, sizeof(m->runtime_id))) return -1;
            if (!(m->runtime_id[0] >= 'a' && m->runtime_id[0] <= 'z')) return -1;
            for (char *q = m->runtime_id; *q; q++)
                if (!((*q >= 'a' && *q <= 'z') || (*q >= '0' && *q <= '9') || *q == '_' || *q == '-'))
                    return -1;
            if (aip_strlcpy(m->runtime_min, ge + 2, sizeof(m->runtime_min)) ||
                aip_semver_parse(m->runtime_min, &sv))
                return -1;
        } else if (jeq(c, key, "interface")) {
            ONCE(F_INTERFACE);
            if (c->t[val].type != JSMN_OBJECT) return -1;
            int is = 0, q = val + 1;
            for (int a = 0; a < c->t[val].size; a++) {
                int ik = q, iv = q + 1;
                if (jeq(c, ik, "inputs")) {
                    if (is & 1 || parse_tensor_list(c, iv, m->inputs, &m->n_inputs)) return -1;
                    is |= 1;
                } else if (jeq(c, ik, "outputs")) {
                    if (is & 2 || parse_tensor_list(c, iv, m->outputs, &m->n_outputs)) return -1;
                    is |= 2;
                } else {
                    return -1;
                }
                q = jskip(c, iv);
            }
            if (is != 3) return -1;
        } else if (jeq(c, key, "safety")) {
            ONCE(F_SAFETY);
            if (jstr(c, val, m->safety, sizeof(m->safety)) || strcmp(m->safety, "QM") != 0) return -1;
        } else if (jeq(c, key, "signature")) {
            ONCE(F_SIGNATURE);
            if (jstr(c, val, m->signature, sizeof(m->signature)) || !aip_pkg_path_ok(m->signature))
                return -1;
        } else if (jeq(c, key, "rollback")) {
            ONCE(F_ROLLBACK);
            if (c->t[val].type != JSMN_OBJECT || c->t[val].size != 1) return -1;
            if (!jeq(c, val + 1, "min_version")) return -1;
            if (jstr(c, val + 2, m->rollback_min, sizeof(m->rollback_min)) ||
                aip_semver_parse(m->rollback_min, &sv))
                return -1;
        } else if (jeq(c, key, "bom")) {
            ONCE(F_BOM);
            if (jstr(c, val, m->bom, sizeof(m->bom)) || !aip_pkg_path_ok(m->bom)) return -1;
        } else {
            return -1;     /* additionalProperties: false */
        }
#undef ONCE
        j = jskip(c, val);
    }
    if (seen != F_ALL) return -1;
    /* rules the schema cannot express (PR #19 packaging.rst): sorted, unique paths */
    for (int f = 1; f < m->n_files; f++)
        if (strcmp(m->files[f - 1].path, m->files[f].path) >= 0) return -1;
    return 0;
}

int aip_manifest_parse(const char *json, size_t len, aip_manifest_t *m)
{
    memset(m, 0, sizeof(*m));
    if (!json || len == 0 || len > AIP_MANIFEST_MAX) return AIP_PKGE_INVALID_PACKAGE;
    jsmn_parser p;
    jsmn_init(&p);
    int n = jsmn_parse(&p, json, len, NULL, 0);
    if (n < 1 || n > 4096) return AIP_PKGE_INVALID_PACKAGE;
    jsmntok_t *t = calloc((size_t)n, sizeof(*t));
    if (!t) return AIP_PKGE_STORAGE_ERROR;
    jsmn_init(&p);
    int got = jsmn_parse(&p, json, len, t, (unsigned)n);
    int rc = AIP_PKGE_INVALID_PACKAGE;
    if (got == n && t[0].type == JSMN_OBJECT) {
        /* nothing but whitespace may follow the root object */
        int tail_ok = 1;
        for (size_t i = (size_t)t[0].end; i < len; i++)
            if (json[i] != ' ' && json[i] != '\n' && json[i] != '\r' && json[i] != '\t') tail_ok = 0;
        jctx_t c = { json, t, n };
        if (tail_ok && jskip(&c, 0) == n && parse_root(&c, m) == 0) rc = AIP_PKGE_OK;
    }
    free(t);
    return rc;
}

int aip_manifest_aggregate(const aip_manifest_t *m, char out[72])
{
    aip_sha256_t c;
    aip_sha256_init(&c);
    for (int i = 0; i < m->n_files; i++) {
        aip_sha256_update(&c, m->files[i].path, strlen(m->files[i].path));
        aip_sha256_update(&c, "\0", 1);
        aip_sha256_update(&c, m->files[i].hash, strlen(m->files[i].hash));
        aip_sha256_update(&c, "\n", 1);
    }
    uint8_t d[32];
    aip_sha256_final(&c, d);
    aip_sha256_tag(d, out);
    return 0;
}

size_t aip_tensor_bytes(const aip_tensor_t *t)
{
    size_t el;
    if (!strcmp(t->dtype, "float32") || !strcmp(t->dtype, "int32")) el = 4;
    else if (!strcmp(t->dtype, "float64") || !strcmp(t->dtype, "int64")) el = 8;
    else if (!strcmp(t->dtype, "float16")) el = 2;
    else el = 1;
    size_t n = el;
    for (int d = 0; d < t->ndim; d++) {
        if (t->dims[d] < 0) return 0;
        n *= (size_t)t->dims[d];
        if (n > AIP_SHM_MAX) return 0;
    }
    return n;
}

const char *aip_manifest_model_file(const aip_manifest_t *m)
{
    for (int i = 0; i < m->n_files; i++)
        if (strncmp(m->files[i].path, "model/", 6) == 0) return m->files[i].path;
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Store                                                                */
/* ------------------------------------------------------------------ */

static int pathf(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
static int pathf(char *out, size_t cap, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return (n < 0 || (size_t)n >= cap) ? -1 : 0;
}

static void load_keys(aip_pkg_store_t *s)
{
    s->n_keys = 0;
    DIR *d = opendir(s->trust);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL && s->n_keys < MAX_KEYS) {
        size_t n = strlen(de->d_name);
        if (n < 5 || strcmp(de->d_name + n - 4, ".pub") != 0) continue;
        char p[1024];
        if (pathf(p, sizeof(p), "%s/%s", s->trust, de->d_name)) continue;
        uint8_t *buf;
        size_t len;
        if (aip_read_file(p, 256, &buf, &len)) continue;
        char hex[130] = { 0 };
        size_t h = 0;
        for (size_t i = 0; i < len && h < 128; i++)
            if (buf[i] != '\n' && buf[i] != '\r' && buf[i] != ' ') hex[h++] = (char)buf[i];
        free(buf);
        if (h != 64 || aip_unhex(s->keys[s->n_keys], 32, hex)) continue;
        uint8_t dg[32];
        aip_sha256(s->keys[s->n_keys], 32, dg);
        aip_hex(s->key_ids[s->n_keys], dg, 8);
        s->n_keys++;
    }
    closedir(d);
}

/* aip_pkg_remove() renames a version to <name>/.removing.<version>.<pid>
 * before deleting it; one cut short (power lost) is finished here. */
static void finish_removals(aip_pkg_store_t *s)
{
    DIR *d = opendir(s->store);
    if (!d) return;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        char top[1024];
        if (de->d_name[0] == '.' || !aip_name_ok(de->d_name) ||
            pathf(top, sizeof(top), "%s/%s", s->store, de->d_name))
            continue;
        DIR *vd = opendir(top);
        if (!vd) continue;
        struct dirent *ve;
        while ((ve = readdir(vd)) != NULL) {
            char gone[1100];
            if (strncmp(ve->d_name, ".removing.", 10) != 0 ||
                pathf(gone, sizeof(gone), "%s/%s", top, ve->d_name))
                continue;
            int e = aip_rmtree(gone);
            aip_log("package store: finished an interrupted removal of %s%s", gone,
                    e ? " (some files remain)" : "");
        }
        closedir(vd);
    }
    closedir(d);
}

aip_pkg_store_t *aip_pkg_open(const char *store_dir, const char *trust_dir)
{
    aip_pkg_store_t *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    pthread_mutex_init(&s->mtx, NULL);
    aip_strlcpy(s->store, store_dir, sizeof(s->store));
    aip_strlcpy(s->trust, trust_dir, sizeof(s->trust));
    if (aip_mkdirs(s->store, 0755) != 0)
        aip_log("package store %s is not writable", s->store);
    load_keys(s);
    finish_removals(s);
    return s;
}

void aip_pkg_close(aip_pkg_store_t *s)
{
    if (!s) return;
    pthread_mutex_destroy(&s->mtx);
    free(s);
}

const char *aip_pkg_trust_dir(const aip_pkg_store_t *s)
{
    return s->trust;
}

int aip_pkg_trusted_keys(aip_pkg_store_t *s)
{
    pthread_mutex_lock(&s->mtx);
    load_keys(s);
    int n = s->n_keys;
    pthread_mutex_unlock(&s->mtx);
    return n;
}

static int read_manifest(const char *dir, uint8_t **bytes, size_t *len, aip_manifest_t *m)
{
    char p[1024];
    if (pathf(p, sizeof(p), "%s/manifest.json", dir)) return AIP_PKGE_INVALID_ARGUMENT;
    int r = aip_read_file(p, AIP_MANIFEST_MAX, bytes, len);
    if (r == -ENOENT) return AIP_PKGE_NOT_FOUND;
    if (r) return AIP_PKGE_INVALID_PACKAGE;
    int rc = aip_manifest_parse((const char *)*bytes, *len, m);
    if (rc) { free(*bytes); *bytes = NULL; }
    return rc;
}

static int is_regular(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISREG(st.st_mode);
}

static int structural_checks(const char *dir, const aip_manifest_t *m)
{
    char p[1024];
    int bom_listed = 0;
    for (int i = 0; i < m->n_files; i++) {
        if (pathf(p, sizeof(p), "%s/%s", dir, m->files[i].path) || !is_regular(p))
            return AIP_PKGE_INVALID_PACKAGE;
        if (strcmp(m->files[i].path, m->bom) == 0) bom_listed = 1;
    }
    /* Finding F1 (docs/UPSTREAM.md): the BOM must be covered by a digest. */
    if (!bom_listed) return AIP_PKGE_INVALID_PACKAGE;
    if (!aip_manifest_model_file(m)) return AIP_PKGE_INVALID_PACKAGE;
    if (pathf(p, sizeof(p), "%s/%s", dir, m->signature) || !is_regular(p))
        return AIP_PKGE_INVALID_PACKAGE;
    return AIP_PKGE_OK;
}

static int copy_rel(const char *src_dir, const char *dst_dir, const char *rel)
{
    char s[1024], d[1024];
    if (pathf(s, sizeof(s), "%s/%s", src_dir, rel) || pathf(d, sizeof(d), "%s/%s", dst_dir, rel))
        return -1;
    char parent[1024];
    aip_strlcpy(parent, d, sizeof(parent));
    char *slash = strrchr(parent, '/');
    if (slash) {
        *slash = '\0';
        if (aip_mkdirs(parent, 0755)) return -1;
    }
    return aip_copy_file(s, d) ? -1 : 0;
}

/* Byte-for-byte comparison of two files of any size. */
static int files_equal(const char *a, const char *b)
{
    FILE *fa = fopen(a, "rb"), *fb = fopen(b, "rb");
    int eq = fa && fb;
    char x[8192], y[8192];
    while (eq) {
        size_t na = fread(x, 1, sizeof(x), fa), nb = fread(y, 1, sizeof(y), fb);
        if (na != nb || memcmp(x, y, na) != 0) eq = 0;
        else if (na == 0) break;
    }
    if (fa) fclose(fa);
    if (fb) fclose(fb);
    return eq;
}

/* The upload holds exactly the stored bytes: manifest, signature and every
 * listed file (m is the upload's manifest; equal manifests list the same
 * files). */
static int same_package(const char *src_dir, const char *dst, const aip_manifest_t *m)
{
    char a[1024], b[1024];
    if (pathf(a, sizeof(a), "%s/manifest.json", src_dir) || pathf(b, sizeof(b), "%s/manifest.json", dst) ||
        !files_equal(a, b))
        return 0;
    if (pathf(a, sizeof(a), "%s/%s", src_dir, m->signature) || pathf(b, sizeof(b), "%s/%s", dst, m->signature) ||
        !files_equal(a, b))
        return 0;
    for (int i = 0; i < m->n_files; i++)
        if (pathf(a, sizeof(a), "%s/%s", src_dir, m->files[i].path) ||
            pathf(b, sizeof(b), "%s/%s", dst, m->files[i].path) || !files_equal(a, b))
            return 0;
    return 1;
}

static void drop_blobs(uint8_t **blob, uint8_t **mon)
{
    if (blob && *blob) { free(*blob); *blob = NULL; }
    if (mon && *mon) { free(*mon); *mon = NULL; }
}

static int verify_locked(aip_pkg_store_t *s, const char *name, const char *version,
                         int write_record, aip_manifest_t *m, char key_id[20],
                         const aip_backend_t **backend, uint8_t **blob, size_t *blob_len,
                         uint8_t **mon, size_t *mon_len);

int aip_pkg_register(aip_pkg_store_t *s, const char *src_dir,
                     char name[AIP_NAME_MAX], char version[AIP_VER_MAX])
{
    aip_manifest_t m;
    uint8_t *mb = NULL;
    size_t ml = 0;
    name[0] = version[0] = '\0';
    if (!src_dir || !*src_dir) return AIP_PKGE_INVALID_ARGUMENT;
    int rc = read_manifest(src_dir, &mb, &ml, &m);
    if (rc) return rc == AIP_PKGE_NOT_FOUND ? AIP_PKGE_INVALID_PACKAGE : rc;
    free(mb);
    rc = structural_checks(src_dir, &m);
    if (rc) return rc;
    aip_strlcpy(name, m.name, AIP_NAME_MAX);
    aip_strlcpy(version, m.version, AIP_VER_MAX);

    char dst[1024], top[1024], stage[1024];
    if (pathf(top, sizeof(top), "%s/%s", s->store, m.name) ||
        pathf(dst, sizeof(dst), "%s/%s", top, m.version) ||
        pathf(stage, sizeof(stage), "%s/.staging.%s.%ld", top, m.version, (long)getpid()))
        return AIP_PKGE_INVALID_ARGUMENT;

    pthread_mutex_lock(&s->mtx);
    /* A version removed while it verified left its aggregate hash behind
     * (aip_pkg_remove): it comes back only with the same bytes. The hash is
     * the manifest's, and a manifest that could ever verify is signed, so
     * other content cannot claim it. Checked before the stored copy, so a
     * forged copy cannot open the way for a different signed package. */
    char tomb[1100];
    uint8_t *tb = NULL;
    size_t tl = 0;
    if (!pathf(tomb, sizeof(tomb), "%s/.removed.%s", top, m.version) &&
        aip_read_file(tomb, 256, &tb, &tl) == 0) {
        char want[80] = "";
        char txt[257];
        memcpy(txt, tb, tl);
        txt[tl] = '\0';
        free(tb);
        if (sscanf(txt, "hash=%79s", want) != 1 || strcmp(want, m.hash) != 0) {
            pthread_mutex_unlock(&s->mtx);
            return AIP_PKGE_IDENTITY_CONFLICT;
        }
    }
    int replace = 0;
    if (aip_file_exists(dst)) {
        /* Identity binds to an authentic copy only. If the stored copy would
         * verify (signed by a trusted key, every hash right), the version is
         * taken: an identical upload is a no-op, anything else is an identity
         * conflict. If it would not (a tampered or unverifiable upload, or a
         * copy damaged in the store), it never was that package: the upload
         * replaces it, so a bad copy cannot block the genuine package and
         * re-registering the genuine package repairs a damaged store. */
        aip_manifest_t sm;
        char kid[20];
        int vr = verify_locked(s, m.name, m.version, 0, &sm, kid, NULL, NULL, NULL, NULL, NULL);
        if (vr == AIP_PKGE_OK || vr == AIP_PKGE_RUNTIME_INCOMPATIBLE) {
            int same = same_package(src_dir, dst, &m);
            pthread_mutex_unlock(&s->mtx);
            return same ? AIP_PKGE_OK : AIP_PKGE_IDENTITY_CONFLICT;
        }
        replace = 1;
    }
    rc = AIP_PKGE_STORAGE_ERROR;
    aip_rmtree(stage);
    if (aip_mkdirs(stage, 0755) == 0 &&
        copy_rel(src_dir, stage, "manifest.json") == 0 &&
        copy_rel(src_dir, stage, m.signature) == 0) {
        int ok = 1;
        for (int i = 0; i < m.n_files && ok; i++)
            ok = copy_rel(src_dir, stage, m.files[i].path) == 0;
        /* publish atomically: partial staging is never visible */
        if (ok && replace) {
            char old[1100];
            if (!pathf(old, sizeof(old), "%s/.old.%s.%ld", top, m.version, (long)getpid()) &&
                rename(dst, old) == 0) {
                if (rename(stage, dst) == 0) rc = AIP_PKGE_OK;
                else rename(old, dst);           /* put the old copy back */
                aip_rmtree(old);
            }
        } else if (ok && rename(stage, dst) == 0) {
            rc = AIP_PKGE_OK;
        }
    }
    if (rc) aip_rmtree(stage);
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

static int read_sig(const char *path, uint8_t sig[64])
{
    uint8_t *b;
    size_t n;
    if (aip_read_file(path, 512, &b, &n)) return -1;
    int rc = -1;
    if (n == 64) {
        memcpy(sig, b, 64);
        rc = 0;
    } else {
        char hex[129] = { 0 };
        size_t h = 0;
        for (size_t i = 0; i < n && h < 128; i++)
            if (b[i] != '\n' && b[i] != '\r' && b[i] != ' ') hex[h++] = (char)b[i];
        if (h == 128 && aip_unhex(sig, 64, hex) == 0) rc = 0;
    }
    free(b);
    return rc;
}

static void drop_record(const char *dir)
{
    char p[1024];
    if (!pathf(p, sizeof(p), "%s/.verified", dir)) unlink(p);
}

/* Full verification of one version. Caller holds s->mtx.
 * want_blob: return the verified bytes of the model file. */
static int verify_locked(aip_pkg_store_t *s, const char *name, const char *version,
                         int write_record, aip_manifest_t *m, char key_id[20],
                         const aip_backend_t **backend, uint8_t **blob, size_t *blob_len,
                         uint8_t **mon, size_t *mon_len)
{
    char dir[1024];
    if (!aip_name_ok(name) || !version || !*version) return AIP_PKGE_INVALID_ARGUMENT;
    if (pathf(dir, sizeof(dir), "%s/%s/%s", s->store, name, version)) return AIP_PKGE_INVALID_ARGUMENT;
    if (!aip_file_exists(dir)) return AIP_PKGE_NOT_FOUND;
    /* the monitor is checked below whether or not the caller wants its bytes */
    uint8_t *mon_own = NULL;
    size_t mon_own_len = 0;
    if (!mon) { mon = &mon_own; mon_len = &mon_own_len; }

    uint8_t *mb = NULL;
    size_t ml = 0;
    int rc = read_manifest(dir, &mb, &ml, m);
    if (rc == AIP_PKGE_NOT_FOUND) return AIP_PKGE_NOT_FOUND;
    if (rc) { drop_record(dir); return AIP_PKGE_SIGNATURE_INVALID; }   /* signed bytes changed */
    if (strcmp(m->name, name) || strcmp(m->version, version)) {
        free(mb);
        drop_record(dir);
        return AIP_PKGE_SIGNATURE_INVALID;
    }

    /* 1. detached signature over the exact manifest bytes */
    char sp[1024];
    uint8_t sig[64];
    load_keys(s);
    int key = -1;
    if (!pathf(sp, sizeof(sp), "%s/%s", dir, m->signature) && read_sig(sp, sig) == 0) {
        for (int k = 0; k < s->n_keys && key < 0; k++)
            if (crypto_ed25519_check(sig, s->keys[k], mb, ml) == 0) key = k;
    }
    free(mb);
    if (key < 0) { drop_record(dir); return AIP_PKGE_SIGNATURE_INVALID; }
    aip_strlcpy(key_id, s->key_ids[key], 20);

    /* 2. every file digest, 3. aggregate digest */
    const char *model_rel = aip_manifest_model_file(m);
    rc = structural_checks(dir, m);
    if (rc) { drop_record(dir); return AIP_PKGE_HASH_MISMATCH; }
    for (int i = 0; i < m->n_files; i++) {
        char fp[1024];
        uint8_t *fb;
        size_t fl;
        if (pathf(fp, sizeof(fp), "%s/%s", dir, m->files[i].path) ||
            aip_read_file(fp, AIP_MODEL_FILE_MAX, &fb, &fl)) {
            drop_blobs(blob, mon);
            drop_record(dir);
            return AIP_PKGE_HASH_MISMATCH;
        }
        uint8_t d[32];
        char tag[72];
        aip_sha256(fb, fl, d);
        aip_sha256_tag(d, tag);
        if (strcmp(tag, m->files[i].hash) != 0) {
            free(fb);
            drop_blobs(blob, mon);
            drop_record(dir);
            return AIP_PKGE_HASH_MISMATCH;
        }
        if (blob && strcmp(m->files[i].path, model_rel) == 0 && !*blob) {
            *blob = fb;              /* these exact bytes were just hashed */
            *blob_len = fl;
        } else if (mon && strcmp(m->files[i].path, AIP_MONITOR_FILE) == 0 && !*mon) {
            *mon = fb;               /* the operating-domain monitor, hashed too */
            *mon_len = fl;
        } else {
            free(fb);
        }
    }
    char agg[72];
    aip_manifest_aggregate(m, agg);
    if (strcmp(agg, m->hash) != 0) {
        drop_blobs(blob, mon);
        drop_record(dir);
        return AIP_PKGE_HASH_MISMATCH;
    }

    /* 4. runtime constraint against the compiled-in runtime */
    const aip_backend_t *be = aip_backend_find(m->runtime_id);
    if (!be || aip_semver_cmp_str(be->version(), m->runtime_min) < 0) {
        drop_blobs(blob, mon);
        drop_record(dir);
        return AIP_PKGE_RUNTIME_INCOMPATIBLE;
    }
    if (backend) *backend = be;

    /* 5. a monitor must fit the model's input: refused here, at verification,
     * rather than when the model is first loaded */
    if (*mon) {
        aip_monitor_t *probe = NULL;
        size_t in_bytes = m->n_inputs == 1 ? aip_tensor_bytes(&m->inputs[0]) : 0;
        int fits = m->n_inputs == 1 && strcmp(m->inputs[0].dtype, "float32") == 0 && in_bytes > 0 &&
                   in_bytes % 4 == 0 && aip_monitor_load(*mon, *mon_len, (uint32_t)(in_bytes / 4), &probe) == 0;
        aip_monitor_free(probe);
        if (!fits) {
            drop_blobs(blob, mon);
            drop_record(dir);
            return AIP_PKGE_INVALID_PACKAGE;
        }
    }

    if (write_record) {
        char rec[512], rp[1024];
        int n = snprintf(rec, sizeof(rec), "hash=%s\nkey_id=%s\nruntime=%s %s\nverified_at=%ld\n",
                         m->hash, key_id, be->id, be->version(), (long)time(NULL));
        if (n < 0 || (size_t)n >= sizeof(rec) || pathf(rp, sizeof(rp), "%s/.verified", dir) ||
            aip_write_file_atomic(rp, rec, (size_t)n)) {
            drop_blobs(blob, mon);
            return AIP_PKGE_STORAGE_ERROR;
        }
    }
    if (mon == &mon_own) free(mon_own);
    return AIP_PKGE_OK;
}

static int has_record(aip_pkg_store_t *s, const char *name, const char *version, const char *file)
{
    char p[1024];
    if (pathf(p, sizeof(p), "%s/%s/%s/%s", s->store, name, version, file)) return 0;
    return aip_file_exists(p);
}

static int read_active(aip_pkg_store_t *s, const char *name, char out[AIP_VER_MAX])
{
    char p[1024];
    out[0] = '\0';
    if (pathf(p, sizeof(p), "%s/%s/ACTIVE", s->store, name)) return -1;
    uint8_t *b;
    size_t n;
    if (aip_read_file(p, 128, &b, &n)) return -1;
    size_t k = 0;
    while (k < n && k < AIP_VER_MAX - 1 && b[k] != '\n' && b[k] != '\r') { out[k] = (char)b[k]; k++; }
    out[k] = '\0';
    free(b);
    return out[0] ? 0 : -1;
}

static int select_version(aip_pkg_store_t *s, const char *name, const char *version)
{
    char p[1024], h[1024], line[AIP_VER_MAX + 2];
    if (pathf(p, sizeof(p), "%s/%s/ACTIVE", s->store, name) ||
        pathf(h, sizeof(h), "%s/%s/HISTORY", s->store, name))
        return AIP_PKGE_STORAGE_ERROR;
    char cur[AIP_VER_MAX];
    if (read_active(s, name, cur) == 0 && strcmp(cur, version) == 0) return AIP_PKGE_OK;
    int n = snprintf(line, sizeof(line), "%s\n", version);
    if (aip_write_file_atomic(p, line, (size_t)n)) return AIP_PKGE_STORAGE_ERROR;
    if (aip_append_line(h, version)) return AIP_PKGE_STORAGE_ERROR;
    return AIP_PKGE_OK;
}

int aip_pkg_verify(aip_pkg_store_t *s, const char *name, const char *version)
{
    aip_manifest_t m;
    char kid[20];
    pthread_mutex_lock(&s->mtx);
    int rc = verify_locked(s, name, version, 1, &m, kid, NULL, NULL, NULL, NULL, NULL);
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

int aip_pkg_activate(aip_pkg_store_t *s, const char *name, const char *version)
{
    aip_manifest_t m;
    char kid[20];
    if (!aip_name_ok(name) || !version || !*version) return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    int rc;
    char dir[1024];
    if (pathf(dir, sizeof(dir), "%s/%s/%s", s->store, name, version) || !aip_file_exists(dir)) {
        rc = AIP_PKGE_NOT_FOUND;
    } else if (!has_record(s, name, version, ".verified")) {
        rc = AIP_PKGE_NOT_VERIFIED;      /* verify() must come first */
    } else {
        rc = verify_locked(s, name, version, 1, &m, kid, NULL, NULL, NULL, NULL, NULL);
        if (rc == AIP_PKGE_OK) rc = select_version(s, name, version);
        else if (rc != AIP_PKGE_STORAGE_ERROR) rc = AIP_PKGE_NOT_VERIFIED;
    }
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

int aip_pkg_approve(aip_pkg_store_t *s, const char *name, const char *version)
{
    aip_manifest_t m;
    char kid[20];
    if (!aip_name_ok(name) || !version || !*version) return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    int rc = verify_locked(s, name, version, 1, &m, kid, NULL, NULL, NULL, NULL, NULL);
    if (rc != AIP_PKGE_OK && rc != AIP_PKGE_NOT_FOUND && rc != AIP_PKGE_STORAGE_ERROR)
        rc = AIP_PKGE_NOT_VERIFIED;
    if (rc == AIP_PKGE_OK) {
        char p[1024], stamp[64];
        int n = snprintf(stamp, sizeof(stamp), "approved_at=%ld\n", (long)time(NULL));
        if (pathf(p, sizeof(p), "%s/%s/%s/.lkg", s->store, name, version) ||
            aip_write_file_atomic(p, stamp, (size_t)n))
            rc = AIP_PKGE_STORAGE_ERROR;
    }
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

const aip_backend_t *aip_pkg_runtime(aip_pkg_store_t *s, const char *name, const char *version)
{
    char p[1024];
    uint8_t *buf = NULL;
    size_t len = 0;
    const aip_backend_t *be = NULL;
    if (!aip_name_ok(name) || !version || !*version || strchr(version, '/')) return NULL;
    pthread_mutex_lock(&s->mtx);
    if (!pathf(p, sizeof(p), "%s/%s/%s/.verified", s->store, name, version) &&
        aip_read_file(p, 4096, &buf, &len) == 0) {
        /* runtime=<id> <version>\n */
        char txt[4097], id[64];
        memcpy(txt, buf, len);
        txt[len] = '\0';
        char *r = strstr(txt, "runtime=");
        if (r && sscanf(r + 8, "%63[^ \n]", id) == 1) be = aip_backend_find(id);
        free(buf);
    }
    pthread_mutex_unlock(&s->mtx);
    return be;
}

/* The version a rollback would select now, under the lock: the newest
 * approved, still-verified predecessor of the active version in HISTORY
 * (PR #19 lifecycle.rst). OK with cand set; NO_ROLLBACK_TARGET;
 * ROLLBACK_FORBIDDEN when the active version's signed floor rules the
 * candidate out (cand is set, but no rollback can select it); NOT_VERIFIED
 * when the active manifest cannot be read. cur gets the active version, or
 * "" if there is none. */
static int rollback_target_locked(aip_pkg_store_t *s, const char *name, char cur[AIP_VER_MAX],
                                  char cand[AIP_VER_MAX])
{
    char dir[1024], h[1024];
    aip_manifest_t cm;
    uint8_t *mb = NULL, *hb = NULL;
    size_t ml, hl;
    cur[0] = cand[0] = '\0';
    if (read_active(s, name, cur) != 0) {                  /* no active selection */
        cur[0] = '\0';
        return AIP_PKGE_NO_ROLLBACK_TARGET;
    }
    if (pathf(dir, sizeof(dir), "%s/%s/%s", s->store, name, cur) ||
        read_manifest(dir, &mb, &ml, &cm) != AIP_PKGE_OK)
        return AIP_PKGE_NOT_VERIFIED;
    free(mb);
    if (pathf(h, sizeof(h), "%s/%s/HISTORY", s->store, name) ||
        aip_read_file(h, 1 << 20, &hb, &hl) != 0)
        return AIP_PKGE_NO_ROLLBACK_TARGET;
    /* walk history newest-first; the first approved, still-verified
     * predecessor is the candidate */
    size_t end = hl;
    while (end > 0 && !cand[0]) {
        size_t e = end;
        while (e > 0 && (hb[e - 1] == '\n' || hb[e - 1] == '\r')) e--;
        size_t b = e;
        while (b > 0 && hb[b - 1] != '\n') b--;
        end = b;
        if (e == b || e - b >= AIP_VER_MAX) continue;
        char v[AIP_VER_MAX];
        memcpy(v, hb + b, e - b);
        v[e - b] = '\0';
        if (strcmp(v, cur) == 0) continue;
        if (!has_record(s, name, v, ".lkg")) continue;
        aip_manifest_t vm;
        char kid[20];
        if (verify_locked(s, name, v, 1, &vm, kid, NULL, NULL, NULL, NULL, NULL) != AIP_PKGE_OK) continue;
        aip_strlcpy(cand, v, AIP_VER_MAX);
    }
    free(hb);
    if (!cand[0]) return AIP_PKGE_NO_ROLLBACK_TARGET;
    if (aip_semver_cmp_str(cand, cm.rollback_min) < 0)
        return AIP_PKGE_ROLLBACK_FORBIDDEN;               /* the active version's signed floor */
    return AIP_PKGE_OK;
}

int aip_pkg_rollback(aip_pkg_store_t *s, const char *name, char version[AIP_VER_MAX])
{
    version[0] = '\0';
    if (!aip_name_ok(name)) return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    char cur[AIP_VER_MAX], cand[AIP_VER_MAX];
    int rc = rollback_target_locked(s, name, cur, cand);
    if (rc == AIP_PKGE_OK) {
        rc = select_version(s, name, cand);
        if (rc == AIP_PKGE_OK) aip_strlcpy(version, cand, AIP_VER_MAX);
    }
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

/* Bytes in the regular files under dir; symlinks are not followed */
static uint64_t tree_bytes(const char *dir)
{
    struct stat st;
    if (lstat(dir, &st) != 0) return 0;
    if (S_ISREG(st.st_mode)) return (uint64_t)st.st_size;
    if (!S_ISDIR(st.st_mode)) return 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    uint64_t n = 0;
    struct dirent *de;
    while ((de = readdir(d)) != NULL) {
        char sub[1100];
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0 ||
            pathf(sub, sizeof(sub), "%s/%s", dir, de->d_name))
            continue;
        n += tree_bytes(sub);
    }
    closedir(d);
    return n;
}

int aip_pkg_remove(aip_pkg_store_t *s, const char *name, const char *version, uint64_t *freed)
{
    if (freed) *freed = 0;
    aip_semver_t sv;
    if (!aip_name_ok(name) || !version || !*version || strchr(version, '/') || version[0] == '.' ||
        aip_semver_parse(version, &sv) != 0)
        return AIP_PKGE_INVALID_ARGUMENT;
    char top[1024], dir[1024], tomb[1100], gone[1100], cur[AIP_VER_MAX], cand[AIP_VER_MAX];
    if (pathf(top, sizeof(top), "%s/%s", s->store, name) || pathf(dir, sizeof(dir), "%s/%s", top, version) ||
        pathf(tomb, sizeof(tomb), "%s/.removed.%s", top, version) ||
        pathf(gone, sizeof(gone), "%s/.removing.%s.%ld", top, version, (long)getpid()))
        return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    int rc = AIP_PKGE_OK;
    if (!aip_file_exists(dir)) {
        rc = AIP_PKGE_NOT_FOUND;
        goto out;
    }
    int rt = rollback_target_locked(s, name, cur, cand);
    if (strcmp(cur, version) == 0 || (rt == AIP_PKGE_OK && strcmp(cand, version) == 0)) {
        rc = AIP_PKGE_VERSION_IN_USE;     /* what runs now, or what a rollback would run */
        goto out;
    }
    /* identity binds to an authentic copy (see aip_pkg_register): if this
     * one verifies, keep its hash so the version only ever means these bytes */
    aip_manifest_t vm;
    char kid[20];
    int vr = verify_locked(s, name, version, 0, &vm, kid, NULL, NULL, NULL, NULL, NULL);
    if (vr == AIP_PKGE_OK || vr == AIP_PKGE_RUNTIME_INCOMPATIBLE) {
        char rec[96];
        int n = snprintf(rec, sizeof(rec), "hash=%s\n", vm.hash);
        if (n < 0 || (size_t)n >= sizeof(rec) || aip_write_file_atomic(tomb, rec, (size_t)n)) {
            rc = AIP_PKGE_STORAGE_ERROR;
            goto out;
        }
    }
    /* gone from the store's view in one step; the files follow */
    uint64_t bytes = tree_bytes(dir);
    if (rename(dir, gone) != 0) {
        rc = AIP_PKGE_STORAGE_ERROR;
        goto out;
    }
    if (freed) *freed = bytes;
    int e = aip_rmtree(gone);
    if (e)
        aip_log("package %s %s removed; some of its files in %s remain (%s), the next start retries",
                name, version, gone, strerror(-e));
out:
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

int aip_pkg_resolve(aip_pkg_store_t *s, const char *name, const char *constraint,
                    aip_resolved_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!aip_name_ok(name)) return AIP_PKGE_INVALID_ARGUMENT;
    if (constraint && *constraint && aip_constraint_ok(constraint, "0.0.0") < 0)
        return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    char cur[AIP_VER_MAX];
    int rc;
    if (read_active(s, name, cur) != 0) {
        rc = AIP_PKGE_NO_ACTIVE_VERSION;
    } else if (aip_constraint_ok(constraint, cur) != 1) {
        rc = AIP_PKGE_VERSION_UNSATISFIED;
    } else if (!has_record(s, name, cur, ".verified")) {
        rc = AIP_PKGE_NOT_VERIFIED;
    } else {
        rc = verify_locked(s, name, cur, 0, &out->man, out->key_id, &out->backend,
                           &out->blob, &out->blob_len, &out->monitor, &out->monitor_len);
        if (rc != AIP_PKGE_OK) rc = AIP_PKGE_NOT_VERIFIED;
        else if (!out->blob) rc = AIP_PKGE_NOT_VERIFIED;
    }
    pthread_mutex_unlock(&s->mtx);
    if (rc) aip_pkg_resolved_free(out);
    return rc;
}

int aip_pkg_read_verified(aip_pkg_store_t *s, const char *name, const char *version,
                          aip_resolved_t *out)
{
    memset(out, 0, sizeof(*out));
    if (!aip_name_ok(name) || !version || !*version) return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    int rc;
    char dir[1024];
    if (pathf(dir, sizeof(dir), "%s/%s/%s", s->store, name, version) || !aip_file_exists(dir)) {
        rc = AIP_PKGE_NOT_FOUND;         /* as activation says for a version it does not have */
    } else if (!has_record(s, name, version, ".verified")) {
        rc = AIP_PKGE_NOT_VERIFIED;
    } else {
        rc = verify_locked(s, name, version, 0, &out->man, out->key_id, &out->backend,
                           &out->blob, &out->blob_len, &out->monitor, &out->monitor_len);
        if (rc != AIP_PKGE_OK || !out->blob) rc = AIP_PKGE_NOT_VERIFIED;
    }
    pthread_mutex_unlock(&s->mtx);
    if (rc) aip_pkg_resolved_free(out);
    return rc;
}

int aip_pkg_resolve_light(aip_pkg_store_t *s, const char *name, const char *constraint,
                          char version[AIP_VER_MAX])
{
    version[0] = '\0';
    if (!aip_name_ok(name)) return AIP_PKGE_INVALID_ARGUMENT;
    if (constraint && *constraint && aip_constraint_ok(constraint, "0.0.0") < 0)
        return AIP_PKGE_INVALID_ARGUMENT;
    pthread_mutex_lock(&s->mtx);
    char cur[AIP_VER_MAX], rp[1024];
    int rc = AIP_PKGE_OK;
    uint8_t *rb = NULL;
    size_t rl = 0;
    if (read_active(s, name, cur) != 0) {
        rc = AIP_PKGE_NO_ACTIVE_VERSION;
    } else if (aip_constraint_ok(constraint, cur) != 1) {
        rc = AIP_PKGE_VERSION_UNSATISFIED;
    } else if (pathf(rp, sizeof(rp), "%s/%s/%s/.verified", s->store, name, cur) ||
               aip_read_file(rp, 4096, &rb, &rl) != 0) {
        rc = AIP_PKGE_NOT_VERIFIED;
    } else {
        /* the record must name a runtime that is still the one compiled in */
        char want[128] = "", *txt = malloc(rl + 1);
        int ok = 0;
        if (txt) {
            memcpy(txt, rb, rl);
            txt[rl] = '\0';
            char *r = strstr(txt, "runtime=");
            if (r) {
                r += 8;
                size_t q = strcspn(r, "\n");
                if (q < sizeof(want)) { memcpy(want, r, q); want[q] = '\0'; }
                char id[64];
                aip_strlcpy(id, want, sizeof(id));
                char *sp = strchr(id, ' ');
                if (sp) {
                    *sp = '\0';
                    const aip_backend_t *be = aip_backend_find(id);
                    ok = be && strcmp(sp + 1, be->version()) == 0;
                }
            }
            free(txt);
        }
        if (!ok) rc = AIP_PKGE_NOT_VERIFIED;
    }
    free(rb);
    if (rc == AIP_PKGE_OK) aip_strlcpy(version, cur, AIP_VER_MAX);
    pthread_mutex_unlock(&s->mtx);
    return rc;
}

void aip_pkg_resolved_free(aip_resolved_t *r)
{
    free(r->blob);
    r->blob = NULL;
    r->blob_len = 0;
    free(r->monitor);
    r->monitor = NULL;
    r->monitor_len = 0;
}

/* ---- listing ---- */

typedef struct { char name[AIP_NAME_MAX]; char version[AIP_VER_MAX]; } nv_t;

static int nv_cmp(const void *a, const void *b)
{
    const nv_t *x = a, *y = b;
    int c = strcmp(x->name, y->name);
    return c ? c : aip_semver_cmp_str(x->version, y->version);
}

static int in_history(aip_pkg_store_t *s, const char *name, const char *version)
{
    char h[1024];
    uint8_t *hb;
    size_t hl;
    if (pathf(h, sizeof(h), "%s/%s/HISTORY", s->store, name) || aip_read_file(h, 1 << 20, &hb, &hl))
        return 0;
    int found = 0;
    size_t vl = strlen(version), i = 0;
    while (i < hl && !found) {
        size_t j = i;
        while (j < hl && hb[j] != '\n') j++;
        size_t e = j;
        while (e > i && hb[e - 1] == '\r') e--;
        if (e - i == vl && memcmp(hb + i, version, vl) == 0) found = 1;
        i = j + 1;
    }
    free(hb);
    return found;
}

int aip_pkg_list(aip_pkg_store_t *s, uint32_t index, aip_msg_pkg_list_t *out)
{
    nv_t *all = NULL;
    size_t n = 0, cap = 0;
    pthread_mutex_lock(&s->mtx);
    DIR *d = opendir(s->store);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.' || !aip_name_ok(de->d_name)) continue;
            char sub[1024];
            if (pathf(sub, sizeof(sub), "%s/%s", s->store, de->d_name)) continue;
            DIR *vd = opendir(sub);
            if (!vd) continue;
            struct dirent *ve;
            while ((ve = readdir(vd)) != NULL) {
                aip_semver_t sv;
                if (ve->d_name[0] == '.' || aip_semver_parse(ve->d_name, &sv)) continue;
                if (n == cap) {
                    cap = cap ? cap * 2 : 16;
                    nv_t *tmp = realloc(all, cap * sizeof(nv_t));
                    if (!tmp) break;
                    all = tmp;
                }
                aip_strlcpy(all[n].name, de->d_name, AIP_NAME_MAX);
                aip_strlcpy(all[n].version, ve->d_name, AIP_VER_MAX);
                n++;
            }
            closedir(vd);
        }
        closedir(d);
    }
    if (n) qsort(all, n, sizeof(nv_t), nv_cmp);
    out->count = (uint32_t)n;
    int rc = -1;
    if (index < n) {
        nv_t *e = &all[index];
        aip_strlcpy(out->name, e->name, sizeof(out->name));
        aip_strlcpy(out->version, e->version, sizeof(out->version));
        char cur[AIP_VER_MAX];
        int active = read_active(s, e->name, cur) == 0 && strcmp(cur, e->version) == 0;
        int verified = has_record(s, e->name, e->version, ".verified");
        out->lkg = (uint32_t)has_record(s, e->name, e->version, ".lkg");
        if (active) out->state = AIP_PKGS_ACTIVE;
        else if (verified && in_history(s, e->name, e->version)) out->state = AIP_PKGS_INACTIVE;
        else if (verified) out->state = AIP_PKGS_VERIFIED;
        else out->state = AIP_PKGS_REGISTERED;
        out->runtime[0] = out->key_id[0] = '\0';
        char rp[1024];
        uint8_t *rb;
        size_t rl;
        if (verified && !pathf(rp, sizeof(rp), "%s/%s/%s/.verified", s->store, e->name, e->version) &&
            aip_read_file(rp, 4096, &rb, &rl) == 0) {
            char *txt = malloc(rl + 1);
            if (txt) {
                memcpy(txt, rb, rl);
                txt[rl] = '\0';
                char *k = strstr(txt, "key_id="), *r = strstr(txt, "runtime=");
                if (k) { k += 7; size_t q = strcspn(k, "\n"); if (q < sizeof(out->key_id)) { memcpy(out->key_id, k, q); out->key_id[q] = '\0'; } }
                if (r) { r += 8; size_t q = strcspn(r, "\n"); if (q < sizeof(out->runtime)) { memcpy(out->runtime, r, q); out->runtime[q] = '\0'; } }
                free(txt);
            }
            free(rb);
        }
        rc = 0;
    }
    pthread_mutex_unlock(&s->mtx);
    free(all);
    return rc;
}
