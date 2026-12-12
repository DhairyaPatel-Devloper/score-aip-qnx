/*
 * aip_secpol.c — Security policy enforcement for the AI Platform
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Uses QNX 8.0's secpol_check_permission() when a security policy
 * is configured. Falls back to allow-all when secpol is absent
 * (typical in development/QEMU).
 *
 * The caller's identity comes from _msg_info, which the kernel
 * fills with the sender's pid, tid, priority and security type_id.
 * No trust is placed in the caller's self-report.
 */

#include <stdio.h>
#include <string.h>
#include <dlfcn.h>

#include "aip_secpol.h"

/*
 * secpol is optional — we dlopen it so the binary runs even
 * on images without a security policy configured.
 */
typedef int (*secpol_check_fn)(unsigned type_id, const char *perm_class,
                                const char *perm_name);

static int           secpol_tried = 0;
static secpol_check_fn secpol_check = NULL;

static void secpol_init(void) {
    if (secpol_tried) return;
    secpol_tried = 1;

    void *lib = dlopen("libsecpol.so", RTLD_LAZY | RTLD_LOCAL);
    if (!lib) return;  /* No secpol — allow all */

    secpol_check = (secpol_check_fn)dlsym(lib, "secpol_check_permission");
    /* Don't dlclose — keep it mapped */
}

int aip_secpol_check(const struct _msg_info *info, const char *action, int strict) {
    secpol_init();

    if (!secpol_check) {
        if (strict) return -1;   /* fail closed (-s) */
        /* No security policy loaded — allow everything.
         * This is the expected case in development and QEMU demos.
         * In a production image, secpol would be configured and
         * this path would not be taken.
         */
        return 0;
    }

    /*
     * Check: does the caller's security type have the
     * "scoreai/<action>" permission?
     *
     * The type_id comes from the kernel via _msg_info —
     * it cannot be forged by the caller.
     */
    int rc = secpol_check(info->type_id, "scoreai", action);
    return (rc == 0) ? 0 : -1;
}
