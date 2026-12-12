#ifndef AIP_RESMGR_H
#define AIP_RESMGR_H

#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/resmgr.h>
#include "aip_model.h"

/* Forward decl */
typedef struct aip_context aip_context_t;

/* Resource manager context — one per service instance */
struct aip_context {
    iofunc_attr_t    attr;
    aip_model_mgr_t *models;
    int              verbose;
    /* Stats */
    uint32_t         total_invokes;
    uint32_t         total_timeouts;
    uint32_t         total_denials;
};

aip_context_t *aip_context_create(const char *backend, int max_models, int verbose);
void           aip_context_destroy(aip_context_t *ctx);
int            aip_resmgr_attach(dispatch_t *dpp, resmgr_attr_t *rattr,
                                 const char *path, aip_context_t *ctx);

#endif
