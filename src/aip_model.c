/*
 * aip_model.c — Model manager: load, unload, invoke, cancel
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

#include "aip_model.h"
#include "scoreai.h"

/* ── Backend registry ────────────────────────────────────────── */
extern const aip_backend_ops_t aip_backend_stub;
/* extern const aip_backend_ops_t aip_backend_ort; */  /* Uncomment when ORT is linked */

static const struct {
    const char              *name;
    const aip_backend_ops_t *ops;
} backends[] = {
    { "stub",        &aip_backend_stub },
    /* { "onnxruntime", &aip_backend_ort }, */
    { NULL, NULL }
};

const aip_backend_ops_t *aip_backend_find(const char *name) {
    for (int i = 0; backends[i].name; i++) {
        if (strcmp(backends[i].name, name) == 0)
            return backends[i].ops;
    }
    return NULL;
}

/* ── Model manager create/destroy ────────────────────────────── */
aip_model_mgr_t *aip_model_mgr_create(const char *backend_name,
                                        int max_models) {
    const aip_backend_ops_t *ops = aip_backend_find(backend_name);
    if (!ops) {
        fprintf(stderr, "score-aip: unknown backend '%s'\n", backend_name);
        return NULL;
    }

    aip_model_mgr_t *mgr = calloc(1, sizeof(*mgr));
    if (!mgr) return NULL;

    mgr->slots = calloc(max_models, sizeof(aip_model_slot_t));
    if (!mgr->slots) { free(mgr); return NULL; }

    mgr->max_models = max_models;
    mgr->count      = 0;
    mgr->next_id    = 1;
    mgr->ops        = ops;

    pthread_mutex_init(&mgr->lock, NULL);

    /* Initialize backend */
    if (ops->init(&mgr->backend_priv) != 0) {
        fprintf(stderr, "score-aip: backend init failed\n");
        free(mgr->slots);
        free(mgr);
        return NULL;
    }

    return mgr;
}

void aip_model_mgr_destroy(aip_model_mgr_t *mgr) {
    if (!mgr) return;

    /* Unload all models */
    for (int i = 0; i < mgr->max_models; i++) {
        if (mgr->slots[i].loaded && mgr->ops->unload) {
            mgr->ops->unload(mgr->backend_priv,
                             mgr->slots[i].backend_priv);
        }
    }

    if (mgr->ops->fini)
        mgr->ops->fini(mgr->backend_priv);

    pthread_mutex_destroy(&mgr->lock);
    free(mgr->slots);
    free(mgr);
}

/* ── Find slot by ID ─────────────────────────────────────────── */
static aip_model_slot_t *find_slot(aip_model_mgr_t *mgr, uint32_t id) {
    for (int i = 0; i < mgr->max_models; i++) {
        if (mgr->slots[i].loaded && mgr->slots[i].id == id)
            return &mgr->slots[i];
    }
    return NULL;
}

/* ── Stop a running job (lock held) ──────────────────────────── */
static void stop_job(aip_model_mgr_t *mgr, aip_model_slot_t *slot) {
    atomic_store(&slot->job.cancel, 1);
    if (mgr->ops->cancel)
        mgr->ops->cancel(mgr->backend_priv, slot->backend_priv);
}

/* ── Free a slot (lock held, model idle) ─────────────────────── */
static void free_slot(aip_model_mgr_t *mgr, aip_model_slot_t *slot) {
    if (mgr->ops->unload)
        mgr->ops->unload(mgr->backend_priv, slot->backend_priv);
    memset(slot, 0, sizeof(*slot));
    mgr->count--;
}

/* ── Load ────────────────────────────────────────────────────── */
int aip_model_load(aip_model_mgr_t *mgr, const char *path,
                   const char *name, uint32_t max_batch,
                   int owner_pid, const void *owner_conn, uint32_t *out_id) {
    pthread_mutex_lock(&mgr->lock);

    int held = 0;
    for (int i = 0; i < mgr->max_models; i++)
        if (mgr->slots[i].loaded && mgr->slots[i].owner_pid == owner_pid)
            held++;

    if (mgr->count >= mgr->max_models || held >= AIP_MAX_MODELS_PER_PID) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EBUSY;
    }

    /* Find empty slot */
    aip_model_slot_t *slot = NULL;
    for (int i = 0; i < mgr->max_models; i++) {
        if (!mgr->slots[i].loaded) {
            slot = &mgr->slots[i];
            break;
        }
    }

    if (!slot) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EBUSY;
    }

    /* Call backend load */
    void *model_priv = NULL;
    int rc = mgr->ops->load(mgr->backend_priv, path, name,
                            max_batch, &model_priv);
    if (rc != 0) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EBACKEND;
    }

    slot->id = mgr->next_id++;
    snprintf(slot->name, sizeof(slot->name), "%s", name);
    snprintf(slot->path, sizeof(slot->path), "%s", path);
    slot->backend_priv = model_priv;
    slot->owner_pid = owner_pid;
    slot->owner_conn = owner_conn;
    slot->orphaned = 0;
    slot->loaded = 1;
    slot->busy   = 0;
    mgr->count++;

    *out_id = slot->id;

    pthread_mutex_unlock(&mgr->lock);
    return SCOREAI_EOK;
}

/* ── Unload ──────────────────────────────────────────────────── */
int aip_model_unload(aip_model_mgr_t *mgr, uint32_t id, int pid) {
    pthread_mutex_lock(&mgr->lock);

    aip_model_slot_t *slot = find_slot(mgr, id);
    if (!slot) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_ENOMODEL;
    }

    if (slot->owner_pid != pid) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EDENIED;
    }

    if (slot->busy) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EBUSY;
    }

    free_slot(mgr, slot);

    pthread_mutex_unlock(&mgr->lock);
    return SCOREAI_EOK;
}

/* ── Invoke ──────────────────────────────────────────────────── */
int aip_model_invoke(aip_model_mgr_t *mgr, uint32_t id, aip_rcvid_t rcvid, int pid,
                     uint64_t deadline_ns, aip_aborted_fn aborted,
                     const void *input, size_t in_size,
                     void *output, size_t out_cap, size_t *out_size) {
    pthread_mutex_lock(&mgr->lock);

    aip_model_slot_t *slot = find_slot(mgr, id);
    if (!slot) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_ENOMODEL;
    }

    if (slot->owner_pid != pid) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EDENIED;
    }

    if (slot->busy || mgr->active >= AIP_MAX_ACTIVE_INVOKES) {
        pthread_mutex_unlock(&mgr->lock);
        return SCOREAI_EBUSY;
    }

    slot->busy = 1;
    mgr->active++;
    slot->invoke_rcvid = rcvid;
    atomic_store(&slot->job.cancel, 0);
    slot->job.deadline_ns = deadline_ns;
    pthread_mutex_unlock(&mgr->lock);

    /* An unblock that arrived before the line above found no job. */
    if (aborted && aborted(rcvid))
        atomic_store(&slot->job.cancel, 1);

    /* Run inference — this is the blocking call */
    int rc = mgr->ops->invoke(mgr->backend_priv, slot->backend_priv,
                              &slot->job, input, in_size,
                              output, out_cap, out_size);
    int result = SCOREAI_EOK;
    if (atomic_load(&slot->job.cancel))
        result = SCOREAI_ECANCEL;
    else if (aip_job_should_stop(&slot->job))
        result = SCOREAI_ETIMEOUT;
    else if (rc != 0)
        result = SCOREAI_EBACKEND;

    pthread_mutex_lock(&mgr->lock);
    slot->busy = 0;
    slot->invoke_rcvid = 0;
    mgr->active--;
    if (slot->orphaned)
        free_slot(mgr, slot);
    pthread_mutex_unlock(&mgr->lock);

    return result;
}

/* ── Cancel ──────────────────────────────────────────────────── */
int aip_model_cancel(aip_model_mgr_t *mgr, uint32_t id, int pid) {
    int rc = SCOREAI_EOK;
    pthread_mutex_lock(&mgr->lock);

    aip_model_slot_t *slot = find_slot(mgr, id);
    if (!slot || !slot->busy)
        rc = SCOREAI_ENOMODEL;
    else if (slot->owner_pid != pid)
        rc = SCOREAI_EDENIED;
    else
        stop_job(mgr, slot);

    /* Lock held across the backend call: the slot cannot be unloaded
     * underneath us (no use-after-free). Backend cancel must not block. */
    pthread_mutex_unlock(&mgr->lock);
    return rc;
}

/* ── Cancel by client (used by the unblock handler) ──────────── */
int aip_model_cancel_by_rcvid(aip_model_mgr_t *mgr, aip_rcvid_t rcvid) {
    int found = 0;
    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_models; i++) {
        aip_model_slot_t *s = &mgr->slots[i];
        if (s->loaded && s->busy && s->invoke_rcvid == rcvid) {
            stop_job(mgr, s);
            found = 1;
            break;
        }
    }
    pthread_mutex_unlock(&mgr->lock);
    return found;
}

/* ── Release on close ────────────────────────────────────────── */
void aip_model_release_conn(aip_model_mgr_t *mgr, const void *owner_conn) {
    pthread_mutex_lock(&mgr->lock);
    for (int i = 0; i < mgr->max_models; i++) {
        aip_model_slot_t *s = &mgr->slots[i];
        if (!s->loaded || s->owner_conn != owner_conn)
            continue;
        if (s->busy) {
            /* The invoke thread still uses the backend handle. */
            s->orphaned = 1;
            s->owner_pid = 0;
            s->owner_conn = NULL;
            stop_job(mgr, s);
        } else {
            free_slot(mgr, s);
        }
    }
    pthread_mutex_unlock(&mgr->lock);
}

/* ── Counters for STATUS ─────────────────────────────────────── */
void aip_model_counts(aip_model_mgr_t *mgr, uint32_t *loaded, uint32_t *active) {
    pthread_mutex_lock(&mgr->lock);
    *loaded = (uint32_t)mgr->count;
    *active = (uint32_t)mgr->active;
    pthread_mutex_unlock(&mgr->lock);
}
