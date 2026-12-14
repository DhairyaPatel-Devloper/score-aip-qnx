/*
 * aip_backends.c - registry of runtimes compiled into this build
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * S-CORE feat_req__ai_platform__static_backend: backends are chosen at build
 * time (make BACKENDS="stub mlp llm onnx"), never at run time.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "aip_backend.h"

#ifdef AIP_HAVE_STUB
extern const aip_backend_t aip_backend_stub;
#endif
#ifdef AIP_HAVE_MLP
extern const aip_backend_t aip_backend_mlp;
#endif
#ifdef AIP_HAVE_LLM
extern const aip_backend_t aip_backend_llm;
#endif
#ifdef AIP_HAVE_ONNX
extern const aip_backend_t aip_backend_onnx;
#endif

static const aip_backend_t *const registry[] = {
#ifdef AIP_HAVE_STUB
    &aip_backend_stub,
#endif
#ifdef AIP_HAVE_MLP
    &aip_backend_mlp,
#endif
#ifdef AIP_HAVE_LLM
    &aip_backend_llm,
#endif
#ifdef AIP_HAVE_ONNX
    &aip_backend_onnx,
#endif
    NULL
};

const aip_backend_t *aip_backend_at(int i)
{
    int n = (int)(sizeof(registry) / sizeof(registry[0])) - 1;
    return (i >= 0 && i < n) ? registry[i] : NULL;
}

const aip_backend_t *aip_backend_find(const char *id)
{
    if (!id) return NULL;
    for (int i = 0; registry[i]; i++)
        if (strcmp(registry[i]->id, id) == 0) return registry[i];
    return NULL;
}

void aip_backend_list(char *out, size_t cap)
{
    size_t o = 0;
    out[0] = '\0';
    for (int i = 0; registry[i]; i++) {
        const char *v = registry[i]->version();
        int n = snprintf(out + o, cap - o, "%s%s %s", i ? "," : "", registry[i]->id,
                         strcmp(v, "0.0.0") == 0 ? "unavailable" : v);
        if (n < 0 || (size_t)n >= cap - o) break;
        o += (size_t)n;
    }
}

long aip_param_long(const char *params, const char *key, long def)
{
    if (!params || !key) return def;
    size_t kl = strlen(key);
    const char *p = params;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n') p++;
        if (strncmp(p, key, kl) == 0 && p[kl] == '=') return strtol(p + kl + 1, NULL, 10);
        while (*p && *p != ' ' && *p != '\t' && *p != '\n') p++;
    }
    return def;
}
