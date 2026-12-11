/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Declarations shaped after QNX SDP 8.0
 * <sys/dispatch.h>; nothing is linked. The real header wins. */
#ifndef AG_STUB_DISPATCH_H
#define AG_STUB_DISPATCH_H

#include <sys/resmgr.h>

typedef union _dispatch_context { resmgr_context_t resmgr_context; } dispatch_context_t;

dispatch_t         *dispatch_create_channel(int chid, unsigned flags);
dispatch_context_t *dispatch_context_alloc(dispatch_t *dpp);
dispatch_context_t *dispatch_block(dispatch_context_t *ctp);
int                 dispatch_handler(dispatch_context_t *ctp);

#endif
