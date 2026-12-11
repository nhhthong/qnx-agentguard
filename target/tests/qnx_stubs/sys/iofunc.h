/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Declarations shaped after QNX SDP 8.0
 * <sys/iofunc.h>, which makes RESMGR_OCB_T an iofunc_ocb_t when included first. */
#ifndef AG_STUB_IOFUNC_H
#define AG_STUB_IOFUNC_H

#include <stdint.h>
#include <sys/types.h>

#ifndef IOFUNC_ATTR_T
#define IOFUNC_ATTR_T struct _iofunc_attr
#endif
#ifndef IOFUNC_OCB_T
#define IOFUNC_OCB_T struct _iofunc_ocb
#endif
#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T IOFUNC_ATTR_T
#endif
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T IOFUNC_OCB_T
#endif

struct _iofunc_attr;   /* file scope, so resmgr.h prototypes name the same structs */
struct _iofunc_ocb;
#include <sys/resmgr.h>

typedef struct _iofunc_attr {
    uint32_t flags;
    mode_t   mode;
    uid_t    uid;
    gid_t    gid;
    off_t    nbytes;
} iofunc_attr_t;

typedef struct _iofunc_ocb {
    IOFUNC_ATTR_T *attr;
    int32_t        ioflag;
    off_t          offset;
    uint16_t       sflag, flags;
} iofunc_ocb_t;

struct _client_info;

void iofunc_func_init(unsigned nconnect, resmgr_connect_funcs_t *connect,
                      unsigned nio, resmgr_io_funcs_t *io);
void iofunc_attr_init(iofunc_attr_t *attr, mode_t mode, iofunc_attr_t *dattr,
                      struct _client_info *info);
int  iofunc_devctl_default(resmgr_context_t *ctp, io_devctl_t *msg, iofunc_ocb_t *ocb);
int  iofunc_read_verify(resmgr_context_t *ctp, io_read_t *msg, iofunc_ocb_t *ocb, int *nonblock);

#endif
