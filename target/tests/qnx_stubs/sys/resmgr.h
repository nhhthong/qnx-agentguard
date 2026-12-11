/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Declarations shaped after QNX SDP 8.0
 * <sys/resmgr.h>; values are placeholders, nothing is linked. The real header wins. */
#ifndef AG_STUB_RESMGR_H
#define AG_STUB_RESMGR_H

#include <stddef.h>
#include <sys/neutrino.h>
#include <sys/iomsg.h>
#include <sys/uio.h>

#ifndef RESMGR_HANDLE_T
#define RESMGR_HANDLE_T void
#endif
#ifndef RESMGR_OCB_T
#define RESMGR_OCB_T void
#endif

enum _file_type { _FTYPE_ANY = 0 };

typedef struct _dispatch dispatch_t;

typedef struct _resmgr_context {
    rcvid_t          rcvid;
    struct _msg_info info;
    void            *msg;
    dispatch_t      *dpp;
    int              id;
    size_t           msg_max_size;
    long             status;
    size_t           offset;
    size_t           size;
    struct iovec     iov[1];
} resmgr_context_t;

typedef struct _resmgr_attr {
    unsigned flags;
    unsigned nparts_max;
    size_t   msg_max_size;
    void    *other_func;
    unsigned reserved[4];
} resmgr_attr_t;

typedef struct _resmgr_connect_funcs { unsigned nfuncs; void *open; } resmgr_connect_funcs_t;
typedef struct _resmgr_io_funcs {
    unsigned nfuncs;
    int (*read)(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb);
    int (*devctl)(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb);
} resmgr_io_funcs_t;

#define _RESMGR_CONNECT_NFUNCS 8
#define _RESMGR_IO_NFUNCS      32
#define _RESMGR_DEFAULT        (-1)
#define _RESMGR_NOREPLY        (-2)

int ag_stub_resmgr_ptr(resmgr_context_t *ctp, void *msg, size_t nbytes);
#define _RESMGR_PTR(ctp, msg, nbytes) ag_stub_resmgr_ptr((ctp), (msg), (nbytes))

int resmgr_attach(dispatch_t *dpp, resmgr_attr_t *attr, const char *path,
                  enum _file_type file_type, unsigned flags,
                  const resmgr_connect_funcs_t *connect_funcs,
                  const resmgr_io_funcs_t *io_funcs, RESMGR_HANDLE_T *handle);

#endif
