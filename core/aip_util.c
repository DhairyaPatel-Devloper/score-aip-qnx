/*
 * aip_util.c - small portable helpers for the score-aip core
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "aip_util.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int aip_verbose = 0;

uint64_t aip_now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int aip_mutex_init_pi(pthread_mutex_t *m)
{
    pthread_mutexattr_t a;
    if (pthread_mutexattr_init(&a) != 0) return pthread_mutex_init(m, NULL);
    int rc = pthread_mutexattr_setprotocol(&a, PTHREAD_PRIO_INHERIT);
    rc = rc == 0 ? pthread_mutex_init(m, &a) : pthread_mutex_init(m, NULL);
    pthread_mutexattr_destroy(&a);
    return rc;
}

void (*aip_log_sink)(const char *line) = NULL;

void aip_log(const char *fmt, ...)
{
    char buf[512];
    static const char prefix[] = "score-aip: ";
    size_t p = sizeof(prefix) - 1;
    memcpy(buf, prefix, p);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + p, sizeof(buf) - p - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    size_t len = p + (size_t)n;
    if (len > sizeof(buf) - 2) len = sizeof(buf) - 2;
    buf[len++] = '\n';
    ssize_t w = write(2, buf, len);       /* one write() per line: threads never interleave */
    (void)w;
    if (aip_log_sink) {                   /* QNX: slog2 (slog2info -b score-aip) */
        buf[len - 1] = '\0';
        aip_log_sink(buf + p);
    }
}

int aip_strlcpy(char *dst, const char *src, size_t cap)
{
    if (cap == 0) return -1;
    size_t n = strlen(src);
    if (n >= cap) {
        memcpy(dst, src, cap - 1);
        dst[cap - 1] = '\0';
        return -1;
    }
    memcpy(dst, src, n + 1);
    return 0;
}

void aip_field(char *dst, size_t cap, const char *src, size_t src_cap)
{
    size_t n = 0;
    while (n < src_cap && src[n] != '\0') n++;
    if (n >= cap) n = cap - 1;
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int aip_read_file(const char *path, size_t max, uint8_t **buf, size_t *len)
{
    *buf = NULL;
    *len = 0;
    int fd = open(path, O_RDONLY);
    if (fd < 0) return -errno;
    struct stat st;
    if (fstat(fd, &st) != 0) { int e = errno; close(fd); return -e; }
    if (!S_ISREG(st.st_mode)) { close(fd); return -EINVAL; }
    if ((uint64_t)st.st_size > max) { close(fd); return -EFBIG; }
    size_t sz = (size_t)st.st_size;
    uint8_t *b = malloc(sz ? sz : 1);
    if (!b) { close(fd); return -ENOMEM; }
    size_t got = 0;
    while (got < sz) {
        ssize_t r = read(fd, b + got, sz - got);
        if (r < 0) { if (errno == EINTR) continue; int e = errno; free(b); close(fd); return -e; }
        if (r == 0) break;
        got += (size_t)r;
    }
    close(fd);
    if (got != sz) { free(b); return -EIO; }
    *buf = b;
    *len = sz;
    return 0;
}

static int write_all(int fd, const void *data, size_t len)
{
    const uint8_t *p = data;
    while (len) {
        ssize_t w = write(fd, p, len);
        if (w < 0) { if (errno == EINTR) continue; return -errno; }
        p += w;
        len -= (size_t)w;
    }
    return 0;
}

static void fsync_parent(const char *path)
{
    char dir[1024];
    aip_strlcpy(dir, path, sizeof(dir));
    char *slash = strrchr(dir, '/');
    if (!slash) return;
    if (slash == dir) slash[1] = '\0'; else *slash = '\0';
    int fd = open(dir, O_RDONLY);
    if (fd >= 0) { (void)fsync(fd); close(fd); }   /* best effort */
}

int aip_write_file_atomic(const char *path, const void *data, size_t len)
{
    char tmp[1100];
    int n = snprintf(tmp, sizeof(tmp), "%s.tmp.%ld", path, (long)getpid());
    if (n < 0 || (size_t)n >= sizeof(tmp)) return -ENAMETOOLONG;
    int fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -errno;
    int rc = write_all(fd, data, len);
    if (rc == 0 && fsync(fd) != 0) rc = -errno;
    close(fd);
    if (rc == 0 && rename(tmp, path) != 0) rc = -errno;
    if (rc != 0) { unlink(tmp); return rc; }
    fsync_parent(path);
    return 0;
}

int aip_append_line(const char *path, const char *line)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (fd < 0) return -errno;
    int rc = write_all(fd, line, strlen(line));
    if (rc == 0) rc = write_all(fd, "\n", 1);
    if (rc == 0 && fsync(fd) != 0) rc = -errno;
    close(fd);
    return rc;
}

int aip_mkdirs(const char *path, unsigned mode)
{
    char buf[1024];
    if (aip_strlcpy(buf, path, sizeof(buf)) != 0) return -ENAMETOOLONG;
    for (char *p = buf + 1; *p; p++) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(buf, (mode_t)mode) != 0 && errno != EEXIST) return -errno;
            *p = '/';
        }
    }
    if (mkdir(buf, (mode_t)mode) != 0 && errno != EEXIST) return -errno;
    return 0;
}

int aip_rmtree(const char *path)
{
    struct stat st;
    if (lstat(path, &st) != 0) return errno == ENOENT ? 0 : -errno;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0 ? 0 : -errno;
    DIR *d = opendir(path);
    if (!d) return -errno;
    struct dirent *de;
    int rc = 0;
    while ((de = readdir(d)) != NULL) {
        if (strcmp(de->d_name, ".") == 0 || strcmp(de->d_name, "..") == 0) continue;
        char sub[1024];
        int n = snprintf(sub, sizeof(sub), "%s/%s", path, de->d_name);
        if (n < 0 || (size_t)n >= sizeof(sub)) { rc = -ENAMETOOLONG; continue; }
        int r = aip_rmtree(sub);
        if (r) rc = r;
    }
    closedir(d);
    if (rmdir(path) != 0) rc = -errno;
    return rc;
}

int aip_copy_file(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY);
    if (in < 0) return -errno;
    int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (out < 0) { int e = errno; close(in); return -e; }
    uint8_t buf[16384];
    int rc = 0;
    for (;;) {
        ssize_t r = read(in, buf, sizeof(buf));
        if (r < 0) { if (errno == EINTR) continue; rc = -errno; break; }
        if (r == 0) break;
        rc = write_all(out, buf, (size_t)r);
        if (rc) break;
    }
    if (rc == 0 && fsync(out) != 0) rc = -errno;
    close(in);
    close(out);
    return rc;
}

int aip_file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

void aip_hex(char *out, const uint8_t *in, size_t n)
{
    static const char hx[] = "0123456789abcdef";
    for (size_t i = 0; i < n; i++) {
        out[2 * i] = hx[in[i] >> 4];
        out[2 * i + 1] = hx[in[i] & 15];
    }
    out[2 * n] = '\0';
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int aip_unhex(uint8_t *out, size_t n, const char *in)
{
    for (size_t i = 0; i < n; i++) {
        int a = hexval(in[2 * i]), b = (a < 0) ? -1 : hexval(in[2 * i + 1]);
        if (a < 0 || b < 0) return -1;
        out[i] = (uint8_t)(a << 4 | b);
    }
    return in[2 * n] == '\0' || in[2 * n] == '\n' || in[2 * n] == '\r' ? 0 : -1;
}

int aip_pkg_path_ok(const char *p)
{
    if (!p || !*p || *p == '/') return 0;
    const char *seg = p;
    for (const char *c = p;; c++) {
        if (*c == '/' || *c == '\0') {
            size_t n = (size_t)(c - seg);
            if (n == 0) return 0;
            if (n == 1 && seg[0] == '.') return 0;
            if (n == 2 && seg[0] == '.' && seg[1] == '.') return 0;
            if (*c == '\0') return 1;
            seg = c + 1;
            continue;
        }
        char ch = *c;
        int ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                 (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
        if (!ok) return 0;
    }
}
