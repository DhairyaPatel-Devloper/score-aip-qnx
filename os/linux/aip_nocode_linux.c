/*
 * aip_nocode_linux.c - no new code after start-up on Linux (score-aip -X)
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * The QNX build denies and locks prot_exec and prot_write_and_exec. Linux has
 * no abilities, so this installs a seccomp filter with the same effect, which
 * also lets CI test the rule (tests/test_nocode.c):
 *   - mmap(), mprotect() and pkey_mprotect() with PROT_EXEC: EPERM, so no
 *     memory becomes executable and no file is mapped as code (dlopen());
 *   - shmat() with SHM_EXEC: EPERM;
 *   - execve() and execveat(): EPERM (on QNX the lockdown already took
 *     spawn and fork);
 *   - a system call through another ABI (32-bit on x86_64): EPERM, so the
 *     numbers checked here cannot be stepped around.
 * SECCOMP_FILTER_FLAG_TSYNC puts the filter on every thread of the process,
 * those that exist now included: like a QNX ability, it is per process.
 * no_new_privs first, as seccomp asks of an unprivileged process; a filter
 * can never be removed, so the rule holds until the process exits.
 */
#include <errno.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <stddef.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/shm.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "aip_nocode.h"

#if defined(__x86_64__)
#define NOCODE_ARCH AUDIT_ARCH_X86_64
#elif defined(__aarch64__)
#define NOCODE_ARCH AUDIT_ARCH_AARCH64
#endif
#ifndef SHM_EXEC
#define SHM_EXEC 0100000
#endif
#ifndef __NR_pkey_mprotect
#define __NR_pkey_mprotect 0xffffffffu      /* matches no system call */
#endif

#if defined(NOCODE_ARCH) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__ && !defined(AIP_NOCODE_OFF)
/* Positions in the program; a jump's offset is counted from the next one */
enum {
    P_LD_ARCH, P_ARCH, P_OTHER_ABI, P_LD_NR, P_EXECVE, P_EXECVEAT, P_MMAP, P_MPROTECT, P_PKEY,
    P_SHMAT, P_ALLOW, P_LD_PROT, P_PROT, P_ALLOW_PROT, P_LD_SHMFLG, P_SHMFLG, P_ALLOW_SHM, P_DENY,
    P_COUNT
};
#define TO(from, to) ((unsigned char)((to) - (from) - 1))
#define LD_ARG2 offsetof(struct seccomp_data, args[2])   /* low 32 bits: little-endian */

int aip_nocode_lock(void)
{
    static const struct sock_filter prog[P_COUNT] = {
        [P_LD_ARCH]    = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, arch)),
        [P_ARCH]       = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, NOCODE_ARCH, TO(P_ARCH, P_LD_NR),
                                  TO(P_ARCH, P_OTHER_ABI)),
        [P_OTHER_ABI]  = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
        [P_LD_NR]      = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(struct seccomp_data, nr)),
        [P_EXECVE]     = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_execve, TO(P_EXECVE, P_DENY), 0),
        [P_EXECVEAT]   = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_execveat, TO(P_EXECVEAT, P_DENY), 0),
        [P_MMAP]       = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mmap, TO(P_MMAP, P_LD_PROT), 0),
        [P_MPROTECT]   = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mprotect, TO(P_MPROTECT, P_LD_PROT), 0),
        [P_PKEY]       = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_pkey_mprotect, TO(P_PKEY, P_LD_PROT), 0),
        [P_SHMAT]      = BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_shmat, TO(P_SHMAT, P_LD_SHMFLG), 0),
        [P_ALLOW]      = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        [P_LD_PROT]    = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, LD_ARG2),
        [P_PROT]       = BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, PROT_EXEC, TO(P_PROT, P_DENY), 0),
        [P_ALLOW_PROT] = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        [P_LD_SHMFLG]  = BPF_STMT(BPF_LD | BPF_W | BPF_ABS, LD_ARG2),
        [P_SHMFLG]     = BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, SHM_EXEC, TO(P_SHMFLG, P_DENY), 0),
        [P_ALLOW_SHM]  = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
        [P_DENY]       = BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
    };
    struct sock_fprog fp = { .len = P_COUNT, .filter = (struct sock_filter *)prog };
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return -errno;
    long rc = syscall(__NR_seccomp, SECCOMP_SET_MODE_FILTER, SECCOMP_FILTER_FLAG_TSYNC, &fp);
    if (rc < 0) return -errno;
    if (rc > 0) return -EAGAIN;              /* a thread could not take the filter */
    return 0;
}
#else
int aip_nocode_lock(void)
{
    return -ENOSYS;          /* make NOCODE=0, or no filter written for this architecture */
}
#endif

const char *aip_nocode_desc(void)
{
    return "seccomp: no executable mapping, no exec, on every thread";
}
