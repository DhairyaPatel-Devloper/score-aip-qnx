/*
 * aip_nocode.h - no new code after start-up (score-aip -X)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Once the service is up it needs no new executable code: its runtimes'
 * libraries are open (ONNX Runtime opens before this point) and its threads
 * exist. aip_nocode_lock() makes that a rule the kernel enforces for the rest
 * of the process's life, so a hijacked service cannot load a library, make
 * memory executable or run another program:
 *  - QNX: the prot_exec and prot_write_and_exec abilities are denied and
 *    locked (spawn and fork are already gone with the lockdown);
 *  - Linux: a seccomp filter on every thread refuses mmap(), mprotect() and
 *    pkey_mprotect() with PROT_EXEC, shmat() with SHM_EXEC, execve() and
 *    execveat(), and any system call made through another ABI.
 * Returns 0, or a negative errno.
 */
#ifndef AIP_NOCODE_H
#define AIP_NOCODE_H

int aip_nocode_lock(void);
const char *aip_nocode_desc(void);    /* what it locks, for the log and status */

#endif
