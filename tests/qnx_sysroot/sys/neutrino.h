#ifndef _QNXSTUB_SYS_NEUTRINO_H
#define _QNXSTUB_SYS_NEUTRINO_H
#include <sys/types.h>
#include <signal.h>
#include <time.h>
typedef long rcvid_t;
typedef struct iovec { void *iov_base; size_t iov_len; } iov_t;
#define SETIOV(_iov, _addr, _len) ((_iov)->iov_base = (void *)(_addr), (_iov)->iov_len = (_len))
struct _msg_info {
    uint32_t nd, srcnd;
    pid_t pid;
    int32_t tid, chid, scoid, coid;
    int16_t priority;
    int16_t flags;
    size_t msglen, srcmsglen, dstmsglen;
    uint32_t type_id;
};
#define _NTO_MI_UNBLOCK_REQ 0x0100
#define _NTO_TIMEOUT_SEND  (1 << 3)
#define _NTO_TIMEOUT_REPLY (1 << 4)
int MsgReply(rcvid_t rcvid, long status, const void *msg, size_t bytes);
int MsgReplyv(rcvid_t rcvid, long status, const iov_t *riov, size_t rparts);
int MsgError(rcvid_t rcvid, int error);
int MsgInfo(rcvid_t rcvid, struct _msg_info *info);
int TimerTimeout(clockid_t id, int flags, const struct sigevent *notify, const uint64_t *ntime, uint64_t *otime);
/* _NTO_TRACE_USERFIRST/_USERLAST live in <sys/trace.h> in the real SDP */
int ThreadCtl(int cmd, void *data);
#define _NTO_TCTL_RUNMASK 4
/* channels, pulses and secure events (QNX 7.1+ / 8.0) */
#define _NTO_SIDE_CHANNEL 0x40000000
#define _NTO_CHF_FIXED_PRIORITY 0x0001
#define _NTO_CHF_COID_DISCONNECT 0x0040
#define _PULSE_CODE_COIDDEATH (-35)
#define _NTO_TIMEOUT_RECEIVE (1 << 2)
struct _pulse {
    uint16_t type;
    uint16_t subtype;
    int8_t code;
    uint8_t zero[3];
    union sigval value;
    int32_t scoid;
};
int ChannelCreate(unsigned flags);
int ChannelDestroy(int chid);
int ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags);
int ConnectDetach(int coid);
int MsgReceivePulse(int chid, void *pulse, size_t bytes, struct _msg_info *info);
int MsgRegisterEvent(struct sigevent *event, int coid);
int MsgUnregisterEvent(const struct sigevent *event);
int MsgDeliverEvent(rcvid_t rcvid, const struct sigevent *event);

/* QNX SDP 8.0 C Library Reference: ConnectClientInfoAble(). The caller sets
 * ability, range_lo and range_hi; the kernel sets flags to 1 if the client
 * holds the ability. */
struct _client_info;
struct _client_able {
    unsigned ability;
    unsigned flags;
    uint64_t range_lo;
    uint64_t range_hi;
};
int ConnectClientInfoAble(int scoid, struct _client_info **info_pp, int flags,
                          struct _client_able * const abilities, const int nable);

#endif
