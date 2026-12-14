/*
 * aip_pkg.h - AI Model Package store and lifecycle
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Implements the Eclipse S-CORE AI Model Package draft
 * (eclipse-score/ai_platform#2, PR #19): manifest checks, register / verify /
 * activate / rollback, and Load resolution to the active verified version.
 * Signatures are Ed25519 over the exact manifest.json bytes; file digests are
 * SHA-256; the aggregate hash is SHA-256 over "path NUL hash LF" records.
 *
 * Store layout on the target:
 *   <store>/<name>/<version>/manifest.json, signatures/, model/, bom/
 *   <store>/<name>/<version>/.verified   verification record
 *   <store>/<name>/<version>/.lkg        last-known-good approval
 *   <store>/<name>/ACTIVE                selected version (atomic rename)
 *   <store>/<name>/HISTORY               versions in activation order
 *   <trust>/<anything>.pub               trusted Ed25519 keys, 64 hex chars
 */
#ifndef AIP_PKG_H
#define AIP_PKG_H

#include <stddef.h>
#include <stdint.h>

#include "aip_proto.h"
#include "aip_backend.h"

/* Error codes: same numbering as SCOREAI_PKG_* in scoreai.h */
enum {
    AIP_PKGE_OK = 0,
    AIP_PKGE_INVALID_PACKAGE,
    AIP_PKGE_IDENTITY_CONFLICT,
    AIP_PKGE_STORAGE_ERROR,
    AIP_PKGE_NOT_FOUND,
    AIP_PKGE_SIGNATURE_INVALID,
    AIP_PKGE_HASH_MISMATCH,
    AIP_PKGE_RUNTIME_INCOMPATIBLE,
    AIP_PKGE_NOT_VERIFIED,
    AIP_PKGE_NO_ROLLBACK_TARGET,
    AIP_PKGE_ROLLBACK_FORBIDDEN,
    AIP_PKGE_NO_ACTIVE_VERSION,
    AIP_PKGE_VERSION_UNSATISFIED,
    AIP_PKGE_INVALID_ARGUMENT,
    /* extension: activation's timing admission (core/aip_core.c, admit()) */
    AIP_PKGE_BUDGET_EXCEEDED,
    /* extension: remove refuses the active version and the rollback target */
    AIP_PKGE_VERSION_IN_USE,
    /* extension: activation refused until the version has run in shadow on the
     * frames its deployment rule asks for (shadow_frames=N) */
    AIP_PKGE_SHADOW_PENDING
};

#define AIP_PKG_MAX_FILES    32
#define AIP_PKG_MAX_TENSORS  8
#define AIP_PKG_MAX_DIMS     8
#define AIP_MANIFEST_MAX     (64 * 1024)
#define AIP_MODEL_FILE_MAX   (64u * 1024 * 1024)

typedef struct {
    char path[AIP_PATH_MAX];
    char hash[72];                     /* "sha256:" + 64 hex */
} aip_pkg_file_t;

typedef struct {
    char    name[64];
    char    dtype[12];
    int     ndim;
    int64_t dims[AIP_PKG_MAX_DIMS];    /* -1 for a named (dynamic) dimension */
} aip_tensor_t;

typedef struct {
    char           name[AIP_NAME_MAX];
    char           version[AIP_VER_MAX];
    char           hash[72];
    aip_pkg_file_t files[AIP_PKG_MAX_FILES];
    int            n_files;
    char           runtime_id[32];
    char           runtime_min[AIP_VER_MAX];
    aip_tensor_t   inputs[AIP_PKG_MAX_TENSORS];
    aip_tensor_t   outputs[AIP_PKG_MAX_TENSORS];
    int            n_inputs, n_outputs;
    char           safety[8];
    char           signature[AIP_PATH_MAX];
    char           rollback_min[AIP_VER_MAX];
    char           bom[AIP_PATH_MAX];
} aip_manifest_t;

typedef struct {
    int  major, minor, patch;
    char pre[AIP_VER_MAX];             /* prerelease identifiers, "" if none */
} aip_semver_t;

typedef struct aip_pkg_store aip_pkg_store_t;

typedef struct {
    aip_manifest_t       man;
    const aip_backend_t *backend;
    uint8_t             *blob;         /* verified bytes of the model file (malloc) */
    size_t               blob_len;
    uint8_t             *monitor;      /* verified bytes of monitor/domain.aipm, NULL if none */
    size_t               monitor_len;
    char                 key_id[20];
} aip_resolved_t;

/* ---- pure functions (unit tested) ---- */
int  aip_manifest_parse(const char *json, size_t len, aip_manifest_t *m);
int  aip_semver_parse(const char *s, aip_semver_t *v);      /* 0 ok, -1 invalid */
int  aip_semver_cmp(const aip_semver_t *a, const aip_semver_t *b);
int  aip_semver_cmp_str(const char *a, const char *b);      /* invalid sorts low */
/* 1 satisfied, 0 not, -1 bad constraint. "*" "=X" ">=X" "^X" or NULL/"" */
int  aip_constraint_ok(const char *constraint, const char *version);
int  aip_name_ok(const char *name);
int  aip_manifest_aggregate(const aip_manifest_t *m, char out[72]);
size_t aip_tensor_bytes(const aip_tensor_t *t);             /* 0 if dynamic */
const char *aip_manifest_model_file(const aip_manifest_t *m); /* first "model/..." */
const char *aip_pkg_errname(int e);

/* ---- store ---- */
aip_pkg_store_t *aip_pkg_open(const char *store_dir, const char *trust_dir);
void aip_pkg_close(aip_pkg_store_t *s);
int  aip_pkg_trusted_keys(aip_pkg_store_t *s);              /* number loaded */
const char *aip_pkg_trust_dir(const aip_pkg_store_t *s);   /* the -K directory */

int  aip_pkg_register(aip_pkg_store_t *s, const char *src_dir,
                      char name[AIP_NAME_MAX], char version[AIP_VER_MAX]);
int  aip_pkg_verify(aip_pkg_store_t *s, const char *name, const char *version);
int  aip_pkg_activate(aip_pkg_store_t *s, const char *name, const char *version);
int  aip_pkg_rollback(aip_pkg_store_t *s, const char *name, char version[AIP_VER_MAX]);
int  aip_pkg_approve(aip_pkg_store_t *s, const char *name, const char *version);
/* Delete a version that is neither active nor the one a rollback would
 * select now (upstream finding F6). A version that verifies leaves a record
 * of its aggregate hash, so it can only be registered again with the same
 * bytes. Crash-safe: the version disappears by rename() first. freed (may
 * be NULL) gets the size of the files it deleted. */
int  aip_pkg_remove(aip_pkg_store_t *s, const char *name, const char *version, uint64_t *freed);
/* Load resolution: active + currently verified + constraint satisfied */
int  aip_pkg_resolve(aip_pkg_store_t *s, const char *name, const char *constraint,
                     aip_resolved_t *out);
void aip_pkg_resolved_free(aip_resolved_t *r);
/* The verified bytes of one exact version, active or not (activation's
 * timing admission measures a candidate before it becomes active). */
int  aip_pkg_read_verified(aip_pkg_store_t *s, const char *name, const char *version,
                           aip_resolved_t *out);
/* Same selection rules as aip_pkg_resolve() without reading the files:
 * active version, verification record present and made with the runtime
 * version compiled in now, constraint satisfied. For models already in memory. */
int  aip_pkg_resolve_light(aip_pkg_store_t *s, const char *name, const char *constraint,
                           char version[AIP_VER_MAX]);
/* index-th (name, version) pair in the store, sorted; count always set */
int  aip_pkg_list(aip_pkg_store_t *s, uint32_t index, aip_msg_pkg_list_t *out);
/* The compiled-in runtime named in a version's verification record; NULL if
 * the version is not verified or names no runtime of this build. */
const aip_backend_t *aip_pkg_runtime(aip_pkg_store_t *s, const char *name, const char *version);

#endif
