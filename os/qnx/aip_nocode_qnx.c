/*
 * aip_nocode_qnx.c - no new code after start-up on QNX (score-aip -X)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * QNX OS 8.0 System Security Guide, Abilities Reference:
 *   prot_exec            memory-map a file descriptor as executable with
 *                        mmap() or mmap_peer() (PROT_EXEC without PROT_WRITE),
 *                        which is how dlopen() maps a library's code;
 *   prot_write_and_exec  mmap(), mmap_handle(), mmap_handle_pid(),
 *                        mmap_peer(), mmap_device_memory() or mprotect() with
 *                        PROT_EXEC otherwise.
 * Both are unprivileged, so a process holds them by default. Denied and
 * locked for root and non-root, as lockdown() does with its 30 abilities.
 */
#include <errno.h>
#include <sys/procmgr.h>

#include "aip_nocode.h"

#ifdef AIP_NOCODE_OFF
/* make NOCODE=0: for an SDP whose headers lack these abilities; -X then
 * refuses to start (the service never serves without what was asked for) */
int aip_nocode_lock(void) { return -ENOSYS; }
const char *aip_nocode_desc(void) { return "not built in (NOCODE=0)"; }
#else
int aip_nocode_lock(void)
{
#define NC (PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK)
    int rc = procmgr_ability(0, NC | PROCMGR_AID_PROT_EXEC, NC | PROCMGR_AID_PROT_WRITE_AND_EXEC,
                             PROCMGR_AID_EOL);
#undef NC
    return rc == EOK ? 0 : -rc;
}

const char *aip_nocode_desc(void)
{
    return "prot_exec and prot_write_and_exec denied and locked";
}
#endif
