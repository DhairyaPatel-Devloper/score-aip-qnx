/*
 * demo_shm.c — Zero-copy buffers through the service, and attacks on them
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 *   1. input written by us is read by the backend without a copy, and the
 *      result appears in our output buffer
 *   2. a sealed buffer cannot be shrunk while the service may be using it
 *   3. a handle created by another process is refused (confused deputy)
 *   4. an unsealed object and a made-up handle are refused
 *
 * Exit code 0 = all checks passed.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <signal.h>
#include <errno.h>
#include <unistd.h>
#include <devctl.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/wait.h>

#include "scoreai.h"
#include "aip_proto.h"

#define BUF_SIZE 4096

static int fails;
#define CHECK(c, what) do { if (c) printf("  PASS  %s\n", what); \
    else { printf("  FAIL  %s\n", what); fails++; } } while (0)

/* Send an invoke whose input is an arbitrary handle. Returns the result. */
static int raw_invoke(int fd, scoreai_model_id id, shm_handle_t h) {
    aip_msg_invoke_t m;
    memset(&m, 0, sizeof(m));
    m.model_id     = id;
    m.flags        = AIP_INVOKE_HAS_INPUT;
    m.input_handle = h;
    m.input_size   = BUF_SIZE;
    if (devctl(fd, AIP_CMD_INVOKE, &m, sizeof(m), NULL) != EOK)
        return SCOREAI_EINTERNAL;
    return m.result;
}

int main(void) {
    printf("=== score-aip-qnx: Zero-Copy Buffer Demo ===\n\n");

    scoreai_t conn;
    scoreai_model_id id;
    scoreai_model_desc_t desc = { .path = "stub:10", .name = "perception" };
    scoreai_buf_t in, out;
    if (scoreai_open(&conn, "/dev/score/aip") != SCOREAI_EOK ||
        scoreai_load(conn, &desc, &id) != SCOREAI_EOK ||
        scoreai_buf_alloc(conn, BUF_SIZE, &in) != SCOREAI_EOK ||
        scoreai_buf_alloc(conn, BUF_SIZE, &out) != SCOREAI_EOK) {
        fprintf(stderr, "setup failed\n");
        return 1;
    }

    unsigned sum = 0;
    for (int i = 0; i < BUF_SIZE; i++) {
        ((unsigned char *)in.base)[i] = (unsigned char)(i * 7);
        sum += (unsigned char)(i * 7);
    }
    memset(out.base, 0, BUF_SIZE);

    scoreai_invoke_t req;
    scoreai_result_t res;
    memset(&req, 0, sizeof(req));
    memset(&res, 0, sizeof(res));
    req.model  = id;
    req.input  = in;
    req.output = out;

    printf("-- 1. Data path\n");
    int ok = 1;
    for (int i = 0; i < 100; i++)       /* handles must not accumulate */
        ok &= scoreai_invoke(conn, &req, &res) == SCOREAI_EOK;
    CHECK(ok, "100 invokes with shared buffers succeed");
    char expect[64];
    snprintf(expect, sizeof(expect), "\"input_bytes\": %d, \"input_sum\": %u",
             BUF_SIZE, sum);
    CHECK(res.output_size > 0 && res.output_size <= BUF_SIZE &&
          strstr(out.base, expect), "backend saw our bytes");
    printf("        output: %.200s\n", (const char *)out.base);

    printf("-- 2. Sealing\n");
    CHECK(ftruncate(in._fd, 0) == -1, "a sealed buffer cannot be shrunk");

    /* Raw requests need their own descriptor and model. */
    int fd = open("/dev/score/aip", O_RDWR);
    struct _server_info info;
    if (fd < 0 || ConnectServerInfo(0, fd, &info) != fd) {
        fprintf(stderr, "cannot connect\n");
        return 1;
    }

    printf("-- 3. Another process's handle\n");
    int p[2];
    shm_handle_t stolen = 0;
    if (pipe(p) != 0)
        return 1;
    pid_t pid = fork();
    if (pid == 0) {                     /* creates a handle for the service */
        shm_handle_t h = 0;
        if (shm_create_handle(in._fd, info.pid, O_RDONLY, &h, 0) == -1)
            _exit(1);
        if (write(p[1], &h, sizeof(h)) != (ssize_t)sizeof(h))
            _exit(1);
        pause();                        /* stay alive: handle stays valid */
        _exit(0);
    }
    close(p[1]);
    int got = pid > 0 && read(p[0], &stolen, sizeof(stolen)) ==
              (ssize_t)sizeof(stolen);
    CHECK(got && raw_invoke(fd, id, stolen) == SCOREAI_EINVAL,
          "a handle created by another process is refused");
    if (pid > 0) {
        kill(pid, SIGKILL);
        waitpid(pid, NULL, 0);
    }

    printf("-- 4. Bad objects\n");
    int plain = shm_open(SHM_ANON, O_RDWR | O_CREAT, 0600);
    shm_handle_t h = 0;
    int made = plain != -1 &&
               shm_ctl(plain, SHMCTL_ANON, 0, BUF_SIZE) != -1 &&
               shm_create_handle(plain, info.pid, O_RDONLY, &h, 0) != -1;
    CHECK(made && raw_invoke(fd, id, h) == SCOREAI_EINVAL,
          "an unsealed object is refused");
    CHECK(raw_invoke(fd, id, (shm_handle_t)0x1234) == SCOREAI_EINVAL,
          "a made-up handle is refused");

    close(fd);
    scoreai_buf_free(conn, &in);
    scoreai_buf_free(conn, &out);
    scoreai_unload(conn, id);
    scoreai_close(conn);

    printf("\nRESULT: %s\n", fails ? "FAIL" : "PASS");
    return fails ? 1 : 0;
}
