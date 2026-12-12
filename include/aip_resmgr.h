#ifndef AIP_RESMGR_H
#define AIP_RESMGR_H

#include <stdint.h>
#include "aip_model.h"

typedef struct aip_context {
    aip_model_mgr_t *models;
    int              verbose;
    uint32_t         total_invokes;
    uint32_t         total_timeouts;
    uint32_t         total_denials;
} aip_context_t;

#endif
