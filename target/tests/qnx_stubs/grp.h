/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Shape after QNX SDP 8.0 setgroups()
 * (https://www.qnx.com/developers/docs/8.0/com.qnx.doc.neutrino.lib_ref/topic/s/setgroups.html);
 * glibc hides it under the strict POSIX mode the check compiles in. The real header wins. */
#ifndef AG_STUB_GRP_H
#define AG_STUB_GRP_H

#include <sys/types.h>

int setgroups(int gidsetsize, const gid_t *grouplist);

#endif
