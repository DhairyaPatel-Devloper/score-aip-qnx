#ifndef _QNXSTUB_POLL_H
#define _QNXSTUB_POLL_H
struct pollfd { int fd; short events; short revents; };
typedef unsigned int nfds_t;
#define POLLIN 0x0001
int poll(struct pollfd *, nfds_t, int);
#endif
