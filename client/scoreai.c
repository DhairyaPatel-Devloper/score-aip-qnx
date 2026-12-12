/*
 * scoreai.c — Client library for /dev/score/aip
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Wraps devctl() calls to the resource manager.
 * The caller's priority is inherited by the service thread
 * via QNX's default message-passing behaviour.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <devctl.h>
#include <time.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/neutrino.h>

#include "scoreai.h"
#include "aip_proto.h"

struct scoreai_conn {
    int   fd;
    pid_t server_pid;   /* buffer handles are created for this process */
};

/* devctl() itself failed: was it a refusal or something else? */
static int devctl_error(int rc) {
    return (rc == EACCES || rc == EPERM) ? SCOREAI_EDENIED : SCOREAI_EINTERNAL;
}

/* ── Connection ──────────────────────────────────────────────── */
int scoreai_open(scoreai_t *conn, const char *devpath) {
    if (!conn) return SCOREAI_EINVAL;
    if (!devpath) devpath = "/dev/score/aip";

    struct scoreai_conn *c = calloc(1, sizeof(*c));
    if (!c) return SCOREAI_EINTERNAL;

    c->fd = open(devpath, O_RDWR);
    if (c->fd < 0) {
        free(c);
        return SCOREAI_EINTERNAL;
    }

    /* Ask the kernel, not the service, who is on the other end. */
    struct _server_info info;
    if (ConnectServerInfo(0, c->fd, &info) != c->fd) {
        close(c->fd);
        free(c);
        return SCOREAI_EINTERNAL;
    }
    c->server_pid = info.pid;

    *conn = c;
    return SCOREAI_EOK;
}

void scoreai_close(scoreai_t conn) {
    if (!conn) return;
    close(conn->fd);
    free(conn);
}

/* ── Model lifecycle ─────────────────────────────────────────── */
int scoreai_load(scoreai_t conn, const scoreai_model_desc_t *desc,
                 scoreai_model_id *out_id) {
    if (!conn || !desc || !out_id) return SCOREAI_EINVAL;

    aip_msg_load_t msg;
    memset(&msg, 0, sizeof(msg));
    if (desc->path) strncpy(msg.path, desc->path, sizeof(msg.path) - 1);
    if (desc->name) strncpy(msg.name, desc->name, sizeof(msg.name) - 1);
    msg.max_batch = desc->max_batch;

    int rc = devctl(conn->fd, AIP_CMD_LOAD, &msg, sizeof(msg), NULL);
    if (rc != EOK) return devctl_error(rc);

    *out_id = msg.model_id;
    return msg.result;
}

int scoreai_unload(scoreai_t conn, scoreai_model_id id) {
    if (!conn) return SCOREAI_EINVAL;

    aip_msg_unload_t msg = { .model_id = id };
    int rc = devctl(conn->fd, AIP_CMD_UNLOAD, &msg, sizeof(msg), NULL);
    if (rc != EOK) return devctl_error(rc);
    return msg.result;
}

/* ── Buffers ─────────────────────────────────────────────────── */
int scoreai_buf_alloc(scoreai_t conn, size_t size, scoreai_buf_t *buf) {
    if (!conn || !buf || size == 0 || size > SCOREAI_BUF_MAX)
        return SCOREAI_EINVAL;
    memset(buf, 0, sizeof(*buf));

    int fd = shm_open(SHM_ANON, O_RDWR | O_CREAT, 0600);
    if (fd == -1)
        return SCOREAI_EINTERNAL;

    void *p = MAP_FAILED;
    if (shm_ctl(fd, SHMCTL_ANON | SHMCTL_SEAL, 0, size) != -1)
        p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (p == MAP_FAILED) {
        close(fd);
        return SCOREAI_EINTERNAL;
    }

    buf->base = p;
    buf->size = size;
    buf->_fd  = fd;
    return SCOREAI_EOK;
}

void scoreai_buf_free(scoreai_t conn, scoreai_buf_t *buf) {
    (void)conn;
    if (!buf || !buf->base)
        return;
    munmap(buf->base, buf->size);
    close(buf->_fd);
    memset(buf, 0, sizeof(*buf));
}

/* ── Inference ───────────────────────────────────────────────── */
int scoreai_invoke(scoreai_t conn, scoreai_invoke_t *req,
                   scoreai_result_t *res) {
    if (!conn || !req || !res) return SCOREAI_EINVAL;

    aip_msg_invoke_t msg;
    memset(&msg, 0, sizeof(msg));
    msg.model_id       = req->model;
    msg.deadline_ns    = req->deadline_ns;

    /* One single-use handle per buffer and request, openable only by the
     * service: read-only for input, read-write for output. */
    shm_handle_t in_h = 0, out_h = 0;
    if (req->input.base) {
        if (shm_create_handle(req->input._fd, conn->server_pid, O_RDONLY,
                              &in_h, 0) == -1)
            return SCOREAI_EINTERNAL;
        msg.flags       |= AIP_INVOKE_HAS_INPUT;
        msg.input_handle = in_h;
        msg.input_size   = req->input.size;
    }
    if (req->output.base) {
        if (shm_create_handle(req->output._fd, conn->server_pid, O_RDWR,
                              &out_h, 0) == -1) {
            if (req->input.base) shm_delete_handle(in_h);
            return SCOREAI_EINTERNAL;
        }
        msg.flags          |= AIP_INVOKE_HAS_OUTPUT;
        msg.output_handle   = out_h;
        msg.output_capacity = req->output.size;
    }

    /*
     * TimerTimeout applies to the next blocking kernel call, so nothing
     * may come between it and devctl().
     *
     * If a deadline is set, arm TimerTimeout so the kernel
     * sends an unblock pulse if we exceed it. This is the
     * key QNX mechanism: the resource manager receives
     * _NTO_CHF_UNBLOCK and can cancel the backend job.
     */
    if (req->deadline_ns > 0) {
        uint64_t now = scoreai_clock_ns();
        if (req->deadline_ns > now) {
            uint64_t timeout_ns = req->deadline_ns - now;
            struct sigevent ev;
            SIGEV_UNBLOCK_INIT(&ev);
            TimerTimeout(CLOCK_MONOTONIC,
                         _NTO_TIMEOUT_SEND | _NTO_TIMEOUT_REPLY,
                         &ev, &timeout_ns, NULL);
        }
    }

    int rc = devctl(conn->fd, AIP_CMD_INVOKE, &msg, sizeof(msg), NULL);

    /* Opening a handle consumes it. Delete any the service did not use, or
     * they count against this process's handle limit. */
    if (req->input.base)  shm_delete_handle(in_h);
    if (req->output.base) shm_delete_handle(out_h);

    if (rc == ETIMEDOUT) {
        res->status = SCOREAI_ETIMEOUT;
        res->output_size = 0;
        res->latency_ns = 0;
        return SCOREAI_ETIMEOUT;
    }
    if (rc != EOK) return devctl_error(rc);

    res->status      = msg.result;
    res->output_size = msg.output_size;
    res->latency_ns  = msg.latency_ns;
    return msg.result;
}

int scoreai_cancel(scoreai_t conn, scoreai_model_id model) {
    if (!conn) return SCOREAI_EINVAL;

    aip_msg_cancel_t msg = { .model_id = model };
    int rc = devctl(conn->fd, AIP_CMD_CANCEL, &msg, sizeof(msg), NULL);
    if (rc != EOK) return devctl_error(rc);
    return msg.result;
}

/* ── Utility ─────────────────────────────────────────────────── */
uint64_t scoreai_clock_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

uint64_t scoreai_deadline_from_ms(uint32_t ms) {
    return scoreai_clock_ns() + (uint64_t)ms * 1000000ULL;
}

const char *scoreai_strerror(int code) {
    switch (code) {
    case SCOREAI_EOK:       return "success";
    case SCOREAI_ETIMEOUT:  return "deadline expired";
    case SCOREAI_EDENIED:   return "access denied by security policy";
    case SCOREAI_ENOMODEL:  return "model not loaded";
    case SCOREAI_EBUSY:     return "all inference slots busy";
    case SCOREAI_EBACKEND:  return "backend error";
    case SCOREAI_EINVAL:    return "invalid argument";
    case SCOREAI_ECANCEL:   return "cancelled";
    case SCOREAI_EINTERNAL: return "internal error";
    default:                return "unknown error";
    }
}
