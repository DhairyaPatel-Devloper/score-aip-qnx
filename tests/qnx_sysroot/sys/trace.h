#ifndef _QNXSTUB_SYS_TRACE_H
#define _QNXSTUB_SYS_TRACE_H
int trace_logi(int code, unsigned int d1, unsigned int d2);
int trace_logf(int code, const char *fmt, ...);
#endif
