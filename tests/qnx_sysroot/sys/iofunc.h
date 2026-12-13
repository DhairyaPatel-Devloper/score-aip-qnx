#ifndef _QNXSTUB_SYS_IOFUNC_H
#define _QNXSTUB_SYS_IOFUNC_H
#include <sys/types.h>
#include <sys/resmgr.h>
typedef struct _iofunc_attr { uint32_t flags; mode_t mode; uid_t uid; gid_t gid; void *mount; } iofunc_attr_t;
typedef struct _iofunc_ocb { iofunc_attr_t *attr; int32_t ioflag; off_t offset; uint16_t sflag; uint16_t flags; } iofunc_ocb_t;
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T iofunc_ocb_t
#endif
/* QNX SDP 8.0 Getting Started: Device control I/O function handler */
struct _io_devctl { uint16_t type; uint16_t combine_len; int32_t dcmd; uint32_t nbytes; int32_t zero; };
struct _io_devctl_reply { uint32_t zero; int32_t ret_val; uint32_t nbytes; int32_t zero2; };
typedef union { struct _io_devctl i; struct _io_devctl_reply o; } io_devctl_t;
/* QNX SDP 8.0 Getting Started: Read I/O function handler */
struct _io_read { uint16_t type; uint16_t combine_len; uint32_t nbytes; uint32_t xtype; uint32_t nbytes_hi; };
typedef union { struct _io_read i; } io_read_t;
#define _IO_XTYPE_MASK 0x000000ffU
#define _IO_XTYPE_NONE 0x00000000U
#define _IO_READ_GET_NBYTES(_msg) ((uint64_t)(_msg)->i.nbytes)
struct _io_pulse { uint16_t type; uint16_t subtype; int8_t code; uint8_t zero[3]; union sigval value; int32_t scoid; };
typedef struct _io_pulse io_pulse_t;
typedef struct _resmgr_connect_funcs {
    unsigned nfuncs;
    int (*open)(resmgr_context_t *ctp, void *msg, void *handle, void *extra);
    int (*unlink)(resmgr_context_t *ctp, void *msg, void *handle, void *reserved);
} resmgr_connect_funcs_t;
typedef struct _resmgr_io_funcs {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb);
    int (*write)(resmgr_context_t *ctp, void *msg, RESMGR_OCB_T *ocb);
    int (*close_ocb)(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *ocb);
    int (*devctl)(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb);
    int (*unblock)(resmgr_context_t *ctp, io_pulse_t *msg, RESMGR_OCB_T *ocb);
    int (*lock_ocb)(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *ocb);
    int (*read64)(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb);
    int (*unlock_ocb)(resmgr_context_t *ctp, void *reserved, RESMGR_OCB_T *ocb);
} resmgr_io_funcs_t;
#define _RESMGR_CONNECT_NFUNCS 8
#define _RESMGR_IO_NFUNCS 30
void iofunc_func_init(unsigned nconnect, resmgr_connect_funcs_t *connect, unsigned nio, resmgr_io_funcs_t *io);
void iofunc_attr_init(iofunc_attr_t *attr, mode_t mode, iofunc_attr_t *dattr, void *info);
int iofunc_devctl_default(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb);
int iofunc_close_ocb_default(resmgr_context_t *ctp, void *reserved, iofunc_ocb_t *ocb);
int iofunc_unblock_default(resmgr_context_t *ctp, io_pulse_t *msg, iofunc_ocb_t *ocb);
int iofunc_read_verify(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb, int *nonblock);
int iofunc_attr_lock(iofunc_attr_t *attr);
int iofunc_attr_unlock(iofunc_attr_t *attr);
int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path, int file_type, unsigned flags,
                  const resmgr_connect_funcs_t *connect_funcs, const resmgr_io_funcs_t *io_funcs, void *handle);
#endif
