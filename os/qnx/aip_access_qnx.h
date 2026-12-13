/*
 * aip_access_qnx.h - per-operation access control for the QNX service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Permissions of the custom secpol class "scoreai" (policy/scoreai.policy):
 *   load       open a model session (signed package)
 *   invoke     run inference on a session
 *   lifecycle  register / verify / activate / approve / rollback packages
 *   admin      developer-mode loads of unsigned raw backend paths
 */
#ifndef AIP_ACCESS_QNX_H
#define AIP_ACCESS_QNX_H

#include <stddef.h>
#include <sys/neutrino.h>

enum {
    AIP_PERM_LOAD = 0,
    AIP_PERM_INVOKE,
    AIP_PERM_LIFECYCLE,
    AIP_PERM_ADMIN,
    AIP_PERM_COUNT
};

/* strict: require a loaded security policy (deny everything without one).
 * Writes a one-line description of what is in force to desc. */
int aip_access_init(int strict, char *desc, size_t desc_len);

/* 1 if the sender of the message described by info has the permission.
 * info is filled by the kernel at MsgReceive time; the client cannot forge it. */
int aip_access_check(const struct _msg_info *info, int perm);

#endif
