#ifndef _QNXSTUB_SYS_RESMGR_H
#define _QNXSTUB_SYS_RESMGR_H
#include <sys/types.h>
#include <sys/neutrino.h>
typedef struct _dispatch dispatch_t;
typedef union _resmgr_iomsgs resmgr_iomsgs_t;
/* QNX SDP 8.0 C Library Reference: resmgr_context_t */
typedef struct _resmgr_context {
    rcvid_t                 rcvid;
    struct _msg_info        info;
    resmgr_iomsgs_t        *msg;
    dispatch_t             *dpp;
    int                     id;
    void                   *extra;
    size_t                  msg_max_size;
    long                    status;
    size_t                  offset;
    size_t                  size;
    iov_t                   iov[1];
} resmgr_context_t;
typedef struct _resmgr_attr {
    unsigned flags;
    unsigned nparts_max;
    size_t   msg_max_size;
    int    (*other_func)(resmgr_context_t *, void *);
    unsigned reserved[4];
} resmgr_attr_t;
#define _RESMGR_DEFAULT  (-1)
#define _RESMGR_NOREPLY  (-2)
#define _RESMGR_ERRNO(e) (-(e))
#define _FTYPE_ANY 0
ssize_t resmgr_msgread(resmgr_context_t *ctp, void *msg, size_t size, size_t offset);
#endif
