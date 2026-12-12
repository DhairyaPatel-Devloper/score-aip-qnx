/*
 * demo_fuzz.c — Red-team regression test for the AI Platform service
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Sends malformed and hostile requests and checks that the service
 * rejects them and stays alive:
 *   1. truncated payloads for every command
 *   2. unknown commands
 *   3. random garbage payloads (deterministic seed)
 *   4. a second process trying to unload a model it does not own
 *   5. clients that die without unloading
 * Exit code 0 = all checks passed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <unistd.h>
#include <sys/wait.h>
#include <devctl.h>
#include <sys/iomsg.h>
#include <sys/neutrino.h>
#include "scoreai.h"
#include "aip_proto.h"

static int fails;
#define CHECK(c, what) do { if (c) printf("  PASS  %s\n", what); \
    else { printf("  FAIL  %s\n", what); fails++; } } while (0)

static int dc(int fd, int cmd, void *buf, size_t n) {
    return devctl(fd, cmd, buf, n, NULL);
}

static int alive(int fd) {
    aip_msg_status_t st; memset(&st, 0, sizeof(st));
    return dc(fd, AIP_CMD_STATUS, &st, sizeof(st)) == EOK && st.result == 0;
}

int main(void) {
    int fd = open("/dev/score/aip", O_RDWR);
    if (fd < 0) { perror("open /dev/score/aip"); return 1; }

    printf("=== score-aip-qnx: Fuzz / Red-team Regression ===\n\n");

    printf("-- 1. Truncated payloads\n");
    char tiny[4] = {0};
    int cmds[] = { AIP_CMD_LOAD, AIP_CMD_UNLOAD, AIP_CMD_INVOKE,
                   AIP_CMD_CANCEL, AIP_CMD_STATUS };
    int ok = 1;
    for (unsigned i = 0; i < sizeof(cmds)/sizeof(cmds[0]); i++)
        if (dc(fd, cmds[i], tiny, sizeof(tiny)) != EINVAL) ok = 0;
    CHECK(ok, "every command rejects a 4-byte payload with EINVAL");

    /* Header claims a full payload, but only the header is sent. STATUS
     * (the last entry) is skipped: it never carries one. */
    ok = 1;
    for (unsigned i = 0; i + 1 < sizeof(cmds)/sizeof(cmds[0]); i++) {
        io_devctl_t hdr;
        unsigned char reply[2048];
        memset(&hdr, 0, sizeof(hdr));
        hdr.i.type        = _IO_DEVCTL;
        hdr.i.combine_len = sizeof(hdr.i);
        hdr.i.dcmd        = cmds[i];
        hdr.i.nbytes      = sizeof(aip_msg_load_t);
        if (MsgSend(fd, &hdr, sizeof(hdr.i), reply, sizeof(reply)) != -1 ||
            errno != EINVAL)
            ok = 0;
    }
    CHECK(ok, "a header that overstates nbytes is rejected with EINVAL");

    printf("-- 2. Unknown command\n");
    CHECK(dc(fd, __DIOTF(_DCMD_MISC, 0xFE, int), tiny, sizeof(tiny)) != EOK,
          "unknown devctl is rejected");

    printf("-- 3. Random payloads\n");
    srand(12345);
    unsigned char junk[sizeof(aip_msg_load_t)];
    for (int i = 0; i < 2000; i++) {
        for (size_t j = 0; j < sizeof(junk); j++) junk[j] = (unsigned char)rand();
        dc(fd, cmds[rand() % 5], junk, sizeof(junk));
    }
    CHECK(alive(fd), "service alive after 2000 random requests");

    /* Clean up any junk models the random payloads loaded */
    for (uint32_t mid = 0; mid < 32; mid++) {
        aip_msg_unload_t u; memset(&u, 0, sizeof(u)); u.model_id = mid;
        dc(fd, AIP_CMD_UNLOAD, &u, sizeof(u));  /* ignore rc */
    }

    printf("-- 4. Cross-process ownership\n");
    scoreai_t c = NULL;
    scoreai_open(&c, "/dev/score/aip");
    scoreai_model_desc_t d = { .path = "stub:50", .name = "victim", .max_batch = 1 };
    scoreai_model_id id = 0;
    CHECK(scoreai_load(c, &d, &id) == SCOREAI_EOK, "parent loads a model");

    pid_t pid = fork();
    if (pid == 0) {
        int cfd = open("/dev/score/aip", O_RDWR);
        if (cfd < 0) _exit(2);
        aip_msg_unload_t u; memset(&u, 0, sizeof(u)); u.model_id = id;
        int r = dc(cfd, AIP_CMD_UNLOAD, &u, sizeof(u));
        fprintf(stderr, "  [child pid=%d] unload model=%u: devctl=%d (EPERM=%d)\n",
                (int)getpid(), id, r, EPERM);
        close(cfd);
        _exit((r == EPERM) ? 0 : 1);
    }
    int st = 0; waitpid(pid, &st, 0);
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0,
          "other process cannot unload someone else's model (EDENIED)");
    CHECK(scoreai_unload(c, id) == SCOREAI_EOK, "owner can still unload it");
    CHECK(scoreai_unload(c, id) == SCOREAI_ENOMODEL,
          "unloading it again reports that it is gone");

    printf("-- 5. Models are released when their owner dies\n");
    aip_msg_status_t before, after;
    memset(&before, 0, sizeof(before));
    dc(fd, AIP_CMD_STATUS, &before, sizeof(before));
    for (int i = 0; i < 20; i++) {          /* more than there are slots */
        pid = fork();
        if (pid == 0) {
            scoreai_t cc = NULL;
            scoreai_model_id cid = 0;
            if (scoreai_open(&cc, "/dev/score/aip") != SCOREAI_EOK) _exit(2);
            _exit(scoreai_load(cc, &d, &cid) == SCOREAI_EOK ? 0 : 1);
        }
        st = 0; waitpid(pid, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) break;
    }
    CHECK(WIFEXITED(st) && WEXITSTATUS(st) == 0,
          "20 clients that exit without unloading can all load");
    sleep(1);                                /* close handling is async */
    memset(&after, 0, sizeof(after));
    dc(fd, AIP_CMD_STATUS, &after, sizeof(after));
    CHECK(after.loaded_models == before.loaded_models,
          "their models were released");

    CHECK(alive(fd), "service alive at end");
    printf("\n%s (%d failure%s)\n", fails ? "RESULT: FAIL" : "RESULT: PASS",
           fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
