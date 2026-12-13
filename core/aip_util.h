/*
 * aip_util.h - small portable helpers for the score-aip core
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AIP_UTIL_H
#define AIP_UTIL_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

uint64_t aip_now_ns(void);                         /* CLOCK_MONOTONIC */

/* A mutex with priority inheritance: a low-priority thread that holds it
 * runs at the priority of the highest thread waiting for it, so a QM worker
 * holding the core lock cannot delay the safety path by being preempted.
 * QNX mutexes inherit by default; Linux needs it asked for. Falls back to a
 * plain mutex where the protocol is not supported. */
#include <pthread.h>
int aip_mutex_init_pi(pthread_mutex_t *m);

extern int aip_verbose;
void aip_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* Also receives every log line (without prefix and newline) when set; the
 * QNX build points it at slog2. */
extern void (*aip_log_sink)(const char *line);
#define AIP_DEBUG(...) do { if (aip_verbose) aip_log(__VA_ARGS__); } while (0)

/* Copy a NUL-terminated string into a fixed buffer; always terminates.
 * Returns 0, or -1 if it had to truncate. */
int  aip_strlcpy(char *dst, const char *src, size_t cap);

/* Bounded copy of a field that arrived in a message (may lack a NUL). */
void aip_field(char *dst, size_t cap, const char *src, size_t src_cap);

/* Read a whole file (at most max bytes). Caller frees *buf. 0 / -errno. */
int  aip_read_file(const char *path, size_t max, uint8_t **buf, size_t *len);

/* Write a file atomically: temp file in the same directory, fsync, rename. */
int  aip_write_file_atomic(const char *path, const void *data, size_t len);

/* Append a line to a file and fsync it. */
int  aip_append_line(const char *path, const char *line);

int  aip_mkdirs(const char *path, unsigned mode);  /* mkdir -p */
int  aip_rmtree(const char *path);                 /* rm -rf (no symlink follow) */
int  aip_copy_file(const char *src, const char *dst);
int  aip_file_exists(const char *path);

void aip_hex(char *out, const uint8_t *in, size_t n);   /* out: 2n+1 bytes */
int  aip_unhex(uint8_t *out, size_t n, const char *in); /* 0 / -1 */

/* Relative package path rule from the S-CORE draft: no absolute paths, no
 * "." or ".." segments, segments of [A-Za-z0-9_.-]+ separated by '/'. */
int  aip_pkg_path_ok(const char *p);

#endif
