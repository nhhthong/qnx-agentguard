/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Message layouts shaped after QNX SDP 8.0
 * <sys/iomsg.h>; values are placeholders. The real header wins. */
#ifndef AG_STUB_IOMSG_H
#define AG_STUB_IOMSG_H

#include <stdint.h>

#define _IO_FLAG_RD     0x00000001
#define _IO_FLAG_WR     0x00000002
#define _IO_XTYPE_NONE  0x00000000u
#define _IO_XTYPE_MASK  0x000000ffu

struct _io_devctl       { uint16_t type, combine_len; int32_t dcmd; int32_t nbytes; int32_t zero; };
struct _io_devctl_reply { uint32_t zero; int32_t ret_val; int32_t nbytes; int32_t zero2; };
typedef union { struct _io_devctl i; struct _io_devctl_reply o; } io_devctl_t;

struct _io_read { uint16_t type, combine_len; int32_t nbytes; uint32_t xtype; uint32_t zero; };
typedef union { struct _io_read i; } io_read_t;

#endif
