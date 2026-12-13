/*
 * drive_http.h - tiny HTTP + Server-Sent Events server for demo_drive
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * Serves the live dashboard from the target itself, so a browser on the host
 * (QEMU: -netdev user,hostfwd=tcp::8080-:8080) watches the QNX run directly:
 *   GET /         the dashboard page (demo/drive_ui.html, embedded)
 *   GET /events   text/event-stream, one JSON state object every 100 ms
 *   GET /state    the latest JSON state object
 * POSIX sockets only (QNX: link with -lsocket). Not a general web server:
 * one request per connection, at most 8 event streams, GET only.
 */
#ifndef DRIVE_HTTP_H
#define DRIVE_HTTP_H

#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "drive_ui.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif
#ifndef MSG_DONTWAIT
#define MSG_DONTWAIT 0
#endif

#define DH_MAX_STREAMS 8

static struct {
    int             ls;
    pthread_t       thr;
    atomic_int      stop;
    int             running;
    pthread_mutex_t mtx;
    int             fds[DH_MAX_STREAMS];
    char           *last;
    size_t          last_len;
} g_dh = { .ls = -1, .mtx = PTHREAD_MUTEX_INITIALIZER };

static int dh_send_all(int fd, const char *p, size_t n)
{
    while (n) {
        ssize_t w = send(fd, p, n, MSG_NOSIGNAL);
        if (w <= 0) return -1;
        p += w;
        n -= (size_t)w;
    }
    return 0;
}

static void dh_reply(int fd, const char *status, const char *type, const char *body, size_t len)
{
    char h[256];
    int n = snprintf(h, sizeof(h),
                     "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\n"
                     "Cache-Control: no-cache\r\nConnection: close\r\n\r\n", status, type, len);
    if (dh_send_all(fd, h, (size_t)n) == 0 && len) dh_send_all(fd, body, len);
}

static void dh_serve(int fd)
{
    char req[2048];
    size_t got = 0;
    struct pollfd p = { fd, POLLIN, 0 };
    while (got < sizeof(req) - 1 && poll(&p, 1, 500) > 0) {
        ssize_t r = recv(fd, req + got, sizeof(req) - 1 - got, 0);
        if (r <= 0) break;
        got += (size_t)r;
        req[got] = '\0';
        if (strstr(req, "\r\n\r\n")) break;
    }
    req[got] = '\0';
    if (strncmp(req, "GET ", 4) != 0) { dh_reply(fd, "405 Method Not Allowed", "text/plain", "", 0); close(fd); return; }
    const char *path = req + 4;
    if (!strncmp(path, "/events ", 8)) {
        static const char hdr[] = "HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\n"
                                  "Cache-Control: no-cache\r\nConnection: keep-alive\r\n"
                                  "Access-Control-Allow-Origin: *\r\n\r\n";
        if (dh_send_all(fd, hdr, sizeof(hdr) - 1) != 0) { close(fd); return; }
        pthread_mutex_lock(&g_dh.mtx);
        for (int i = 0; i < DH_MAX_STREAMS; i++)
            if (g_dh.fds[i] < 0) { g_dh.fds[i] = fd; fd = -1; break; }
        pthread_mutex_unlock(&g_dh.mtx);
        if (fd >= 0) close(fd);                      /* too many viewers */
        return;
    }
    if (!strncmp(path, "/state ", 7)) {
        pthread_mutex_lock(&g_dh.mtx);
        if (g_dh.last) dh_reply(fd, "200 OK", "application/json", g_dh.last, g_dh.last_len);
        else dh_reply(fd, "503 Service Unavailable", "text/plain", "", 0);
        pthread_mutex_unlock(&g_dh.mtx);
    } else if (!strncmp(path, "/ ", 2) || !strncmp(path, "/index.html ", 12)) {
        dh_reply(fd, "200 OK", "text/html; charset=utf-8", drive_ui_html, sizeof(drive_ui_html) - 1);
    } else {
        dh_reply(fd, "404 Not Found", "text/plain", "not found\n", 10);
    }
    close(fd);
}

static void *dh_loop(void *arg)
{
    (void)arg;
    while (!atomic_load(&g_dh.stop)) {
        struct pollfd p = { g_dh.ls, POLLIN, 0 };
        if (poll(&p, 1, 200) <= 0) continue;
        int fd = accept(g_dh.ls, NULL, NULL);
        if (fd >= 0) dh_serve(fd);
    }
    return NULL;
}

static int drive_http_start(int port)
{
    for (int i = 0; i < DH_MAX_STREAMS; i++) g_dh.fds[i] = -1;
    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) return -1;
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    struct sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_port = htons((uint16_t)port);
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    if (bind(ls, (struct sockaddr *)&a, sizeof(a)) != 0 || listen(ls, 8) != 0) { close(ls); return -1; }
    g_dh.ls = ls;
    if (pthread_create(&g_dh.thr, NULL, dh_loop, NULL) != 0) { close(ls); g_dh.ls = -1; return -1; }
    g_dh.running = 1;
    fprintf(stderr, "dashboard: http://<target>:%d/\n", port);
    return 0;
}

/* Called from the dashboard thread every 100 ms with one JSON object. */
static void drive_http_publish(const char *json, size_t n)
{
    if (!g_dh.running) return;
    pthread_mutex_lock(&g_dh.mtx);
    char *copy = realloc(g_dh.last, n + 1);
    if (copy) {
        memcpy(copy, json, n);
        copy[n] = '\0';
        g_dh.last = copy;
        g_dh.last_len = n;
    }
    for (int i = 0; i < DH_MAX_STREAMS; i++) {
        int fd = g_dh.fds[i];
        if (fd < 0) continue;
        if (send(fd, "data: ", 6, MSG_NOSIGNAL | MSG_DONTWAIT) != 6 ||
            send(fd, json, n, MSG_NOSIGNAL | MSG_DONTWAIT) != (ssize_t)n ||
            send(fd, "\n\n", 2, MSG_NOSIGNAL | MSG_DONTWAIT) != 2) {
            close(fd);                               /* gone or too slow: drop it */
            g_dh.fds[i] = -1;
        }
    }
    pthread_mutex_unlock(&g_dh.mtx);
}

static void drive_http_stop(void)
{
    if (!g_dh.running) return;
    atomic_store(&g_dh.stop, 1);
    pthread_join(g_dh.thr, NULL);
    close(g_dh.ls);
    pthread_mutex_lock(&g_dh.mtx);
    for (int i = 0; i < DH_MAX_STREAMS; i++)
        if (g_dh.fds[i] >= 0) { close(g_dh.fds[i]); g_dh.fds[i] = -1; }
    free(g_dh.last);
    g_dh.last = NULL;
    pthread_mutex_unlock(&g_dh.mtx);
    g_dh.running = 0;
}

#endif
