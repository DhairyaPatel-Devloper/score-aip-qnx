/*
 * aip_access_qnx.c - secpol permission checks for the QNX service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Default build (SECPOL=1, -DAIP_HAVE_SECPOL): libsecpol.
 *   secpol_get_permission(NULL, "scoreai", <perm>, flags) once at start,
 *   secpol_check_permission(&ctp->info, secpol_type_id(), perm) per request.
 *   With a policy loaded, the client's type must be allowed
 *       allow <client_t> <service_t> : scoreai <perm>;
 *   Without one, libsecpol itself applies the documented fallback: the
 *   service's environment SECPOL_scoreai_<perm>_GID, then SECPOL_scoreai_GID,
 *   then SECPOL_GID names the group the client must have; if none is set the
 *   client must be root. (QNX OS System Security Guide, "Checking custom
 *   permissions when no policy is used".)
 *   -s (strict) passes SECPOL_PERM_STRICT, so without a loaded policy every
 *   permission lookup fails and every request is denied.
 *
 * Fallback build (SECPOL=0): no libsecpol. Development only: everything is
 * allowed, or nothing with -s. `scoreai status` says which one is in force.
 */
#include <stdio.h>
#include <string.h>

#include "aip_access_qnx.h"

#ifdef AIP_HAVE_SECPOL
#include <secpol/secpol.h>

static const char *const k_perm_names[AIP_PERM_COUNT] = { "load", "invoke", "lifecycle", "admin" };
static secpol_permission_t *g_perm[AIP_PERM_COUNT];
static uint32_t g_self_type;

int aip_access_init(int strict, char *desc, size_t desc_len)
{
    uint32_t policy = 0;
    int have_policy = secpol_get_policy_id(&policy) == 0 && policy != 0;
    unsigned flags = strict ? SECPOL_PERM_STRICT : 0;
    int missing = 0;

    /* Permission checking by operation: otype is our own type ID. */
    g_self_type = secpol_type_id();
    for (int i = 0; i < AIP_PERM_COUNT; i++) {
        g_perm[i] = secpol_get_permission(NULL, "scoreai", k_perm_names[i], flags);
        if (!g_perm[i]) missing++;            /* NULL permission = always denied */
    }
    if (have_policy)
        snprintf(desc, desc_len, "secpol policy %u, class scoreai%s", (unsigned)policy,
                 missing ? " (some permissions missing: denied)" : "");
    else if (strict)
        snprintf(desc, desc_len, "secpol strict: no policy loaded, all denied");
    else
        snprintf(desc, desc_len, "secpol, no policy: SECPOL_scoreai_<perm>_GID or root");
    return 0;
}

int aip_access_check(const struct _msg_info *info, int perm)
{
    if (perm < 0 || perm >= AIP_PERM_COUNT || !g_perm[perm]) return 0;
    return secpol_check_permission(info, g_self_type, g_perm[perm]) == 0;
}

#else /* !AIP_HAVE_SECPOL */

static int g_strict;

int aip_access_init(int strict, char *desc, size_t desc_len)
{
    g_strict = strict;
    snprintf(desc, desc_len, strict ? "no libsecpol build, strict: all denied"
                                    : "no libsecpol build: open (development only)");
    return 0;
}

int aip_access_check(const struct _msg_info *info, int perm)
{
    (void)info;
    (void)perm;
    return !g_strict;
}

#endif
