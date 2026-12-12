#ifndef AIP_MODEL_H
#define AIP_MODEL_H

#include <stdint.h>
#include <stddef.h>
#include <pthread.h>

/* Backend interface — each backend implements these */
typedef struct aip_backend_ops {
    const char *name;
    int   (*init)(void **priv);
    void  (*fini)(void *priv);
    int   (*load)(void *priv, const char *path, const char *name,
                  uint32_t max_batch, void **model_priv);
    void  (*unload)(void *priv, void *model_priv);
    int   (*invoke)(void *priv, void *model_priv,
                    const void *input, size_t input_size,
                    void *output, size_t output_cap, size_t *output_size);
    int   (*cancel)(void *priv, void *model_priv);
} aip_backend_ops_t;

/* Model slot */
typedef struct {
    uint32_t    id;
    char        name[64];
    char        path[256];
    void       *backend_priv;   /* Backend-specific model handle */
    int         loaded;
    int         busy;           /* Currently running inference   */
    pthread_t   invoke_tid;     /* Thread running current invoke */
    int         owner_pid;      /* process that loaded the model */
    const void *owner_conn;     /* open connection it was loaded on */
    int         orphaned;       /* owner closed while busy: unload after */
    int         invoke_rcvid;   /* client currently being served */
} aip_model_slot_t;

/* Model manager */
typedef struct aip_model_mgr {
    aip_model_slot_t  *slots;
    int                max_models;
    int                count;
    int                active;      /* invokes currently running */
    uint32_t           next_id;
    pthread_mutex_t    lock;
    /* Backend */
    const aip_backend_ops_t *ops;
    void                    *backend_priv;
} aip_model_mgr_t;

aip_model_mgr_t *aip_model_mgr_create(const char *backend_name, int max_models);
void              aip_model_mgr_destroy(aip_model_mgr_t *mgr);

/* Server pool size. Invokes are capped below it so that threads always
 * remain to receive unblock pulses and short requests. */
#define AIP_POOL_MAX_THREADS    8
#define AIP_MAX_ACTIVE_INVOKES  (AIP_POOL_MAX_THREADS - 2)

/* Most models one process may hold, so one client cannot take every slot. */
#define AIP_MAX_MODELS_PER_PID  8

int  aip_model_load(aip_model_mgr_t *mgr, const char *path,
                    const char *name, uint32_t max_batch, int owner_pid,
                    const void *owner_conn, uint32_t *out_id);
/* Release every model loaded on a connection that is being closed. */
void aip_model_release_conn(aip_model_mgr_t *mgr, const void *owner_conn);
int  aip_model_unload(aip_model_mgr_t *mgr, uint32_t id, int pid);
int  aip_model_invoke(aip_model_mgr_t *mgr, uint32_t id, int rcvid, int pid,
                      const void *input, size_t in_size,
                      void *output, size_t out_cap, size_t *out_size);
/* Cancel the job that is serving the client identified by rcvid.
 * Returns 1 if a running job was found and cancelled, else 0. */
int  aip_model_cancel_by_rcvid(aip_model_mgr_t *mgr, int rcvid);
int  aip_model_cancel(aip_model_mgr_t *mgr, uint32_t id, int pid);

void aip_model_counts(aip_model_mgr_t *mgr, uint32_t *loaded, uint32_t *active);

/* Backend registry */
const aip_backend_ops_t *aip_backend_find(const char *name);

#endif
