#ifndef _QNXSTUB_SECPOL_H
#define _QNXSTUB_SECPOL_H
#include <stdint.h>
#include <sys/neutrino.h>
typedef struct secpol_file secpol_file_t;
typedef struct secpol_permission secpol_permission_t;
enum secpol_get_permission_flags_e { SECPOL_PERM_STRICT = 1 };
/* QNX SDP 8.0 System Security Guide, libsecpol */
secpol_permission_t *secpol_get_permission(secpol_file_t *handle, const char *class_name, const char *permission, unsigned flags);
int secpol_check_permission(const struct _msg_info *info, uint32_t otype, const secpol_permission_t *permission);
uint32_t secpol_type_id(void);
int secpol_get_policy_id(uint32_t *policy_id);
#endif
