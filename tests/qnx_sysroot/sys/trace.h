#ifndef _QNXSTUB_SYS_TRACE_H
#define _QNXSTUB_SYS_TRACE_H
/* the user event code range; the real SDP defines it here, not in
 * <sys/neutrino.h> (a QNX build failed on that in Dec 2026) */
#define _NTO_TRACE_USERFIRST 0
#define _NTO_TRACE_USERLAST 1023
int trace_logi(int code, unsigned int d1, unsigned int d2);
int trace_logf(int code, const char *fmt, ...);
#endif
