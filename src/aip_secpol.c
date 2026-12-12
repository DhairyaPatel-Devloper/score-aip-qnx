/*
 * aip_secpol.c — Security policy enforcement for the AI Platform
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Every request is checked with secpol_check_permission() against the
 * sender's _msg_info, which the kernel fills in; nothing the caller says
 * about itself is trusted.
 *
 * When the system runs without a security policy, libsecpol grants these
 * custom permissions to root only (or to the group named in the service's
 * SECPOL_scoreai_GID environment variable). There is no allow-all path.
 */

#include <stddef.h>
#include <secpol/secpol.h>

#include "aip_secpol.h"

static secpol_permission_t *perms[AIP_PERM_COUNT];

int aip_secpol_init(int strict) {
    static const char *const names[AIP_PERM_COUNT] = { "load", "invoke" };
    unsigned flags = strict ? SECPOL_PERM_STRICT : 0;

    for (int i = 0; i < AIP_PERM_COUNT; i++) {
        perms[i] = secpol_get_permission(NULL, "scoreai", names[i], flags);
        if (!perms[i])
            return -1;
    }
    return 0;
}

int aip_secpol_check(const struct _msg_info *info, aip_perm_t perm) {
    /* Permission by operation: the object type is the service's own type. */
    return secpol_check_permission(info, secpol_type_id(), perms[perm]) == 0
           ? 0 : -1;
}
