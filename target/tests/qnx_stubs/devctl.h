/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Shape after QNX SDP 8.0 <devctl.h>;
 * values are placeholders. The real header wins. */
#ifndef AG_STUB_DEVCTL_H
#define AG_STUB_DEVCTL_H

#define _DCMD_MISC          0x05
#define _POSIX_DEVDIR_NONE  0x00000000u
#define _POSIX_DEVDIR_TO    0x80000000u
#define _POSIX_DEVDIR_FROM  0x40000000u
#define __DION(c, n)        ((unsigned)(((c) << 8) + (n)) | _POSIX_DEVDIR_NONE)
#define __DIOT(c, n, t)     ((unsigned)((sizeof(t) << 16) + ((c) << 8) + (n)) | _POSIX_DEVDIR_TO)
#define __DIOF(c, n, t)     ((unsigned)((sizeof(t) << 16) + ((c) << 8) + (n)) | _POSIX_DEVDIR_FROM)
#define __DIOTF(c, n, t)    ((unsigned)((sizeof(t) << 16) + ((c) << 8) + (n)) | _POSIX_DEVDIR_TO | _POSIX_DEVDIR_FROM)

/* Data that follows a devctl message header, e.g. _DEVCTL_DATA(msg->i). */
#define _DEVCTL_DATA(msg)   ((void *)((char *)&(msg) + sizeof(msg)))

#include <stddef.h>
/* Returns EOK (0) or an errno value directly, not -1 (R12.2). */
int devctl(int fd, int dcmd, void *dev_data_ptr, size_t nbytes, int *dev_info_ptr);

#endif
