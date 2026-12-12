#ifndef AIP_SECPOL_H
#define AIP_SECPOL_H

#include <sys/neutrino.h>

/*
 * Check if the caller (identified by _msg_info) is allowed to
 * use the AI Platform service. Uses QNX 8.0 secpol when available,
 * falls back to allow-all when secpol is not configured.
 *
 * Returns 0 if allowed, -1 if denied.
 */
int aip_secpol_check(const struct _msg_info *info, const char *action, int strict);

#endif
