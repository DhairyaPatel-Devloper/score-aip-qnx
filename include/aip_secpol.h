/*
 * aip_secpol.h — permission checks through libsecpol
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_SECPOL_H
#define AIP_SECPOL_H

#include <sys/neutrino.h>

typedef enum {
    AIP_PERM_LOAD = 0,      /* load and unload models   */
    AIP_PERM_INVOKE,        /* invoke, cancel and status */
    AIP_PERM_COUNT
} aip_perm_t;

/* Look up the "scoreai" permissions. With strict set this fails unless a
 * security policy is in use and defines them. Returns 0 on success. */
int aip_secpol_init(int strict);

/* 0 if the sender described by the kernel-filled info holds perm. */
int aip_secpol_check(const struct _msg_info *info, aip_perm_t perm);

#endif /* AIP_SECPOL_H */
