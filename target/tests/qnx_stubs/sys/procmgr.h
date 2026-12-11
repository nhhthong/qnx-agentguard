/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Names after QNX SDP 8.0 <sys/procmgr.h>;
 * values are placeholders. procmgr_ability returns EOK or an error number. */
#ifndef AG_STUB_PROCMGR_H
#define AG_STUB_PROCMGR_H

#include <sys/types.h>

#define PROCMGR_ADN_ROOT     0x80000000u
#define PROCMGR_ADN_NONROOT  0x40000000u
#define PROCMGR_AOP_DENY     0x00010000u
#define PROCMGR_AOP_ALLOW    0x00020000u
#define PROCMGR_AOP_LOCK     0x00040000u
#define PROCMGR_AID_EOL      0x00008000u
#define PROCMGR_AID_SPAWN    1u
#define PROCMGR_AID_FORK     2u
#define PROCMGR_AID_PRIORITY 3u
#define PROCMGR_AID_PUBLIC_CHANNEL 4u
#define PROCMGR_AID_PATHSPACE      5u
#define PROCMGR_AID_SIGNAL         6u
#define PROCMGR_AID_SPAWN_SETUID   7u
#define PROCMGR_AID_SPAWN_SETGID   8u
#define PROCMGR_AID_SETUID         9u
#define PROCMGR_AID_SETGID         10u

int procmgr_ability(pid_t pid, unsigned ability, ...);

#endif
