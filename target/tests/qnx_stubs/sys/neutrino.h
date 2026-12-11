/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. Declarations shaped after QNX SDP 8.0
 * <sys/neutrino.h>; values are placeholders, nothing is linked. The real header wins. */
#ifndef AG_STUB_NEUTRINO_H
#define AG_STUB_NEUTRINO_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef long rcvid_t;

#define _NTO_CHF_PRIVATE       0x00100000
#define _NTO_SIDE_CHANNEL      0x40000000
#define _PULSE_CODE_MINAVAIL   0

struct _pulse {
    uint16_t type, subtype;
    int8_t   code;
    uint8_t  zero[3];
    union { int sival_int; void *sival_ptr; } value;
    int32_t  scoid;
};

struct _msg_info {
    uint32_t nd, srcnd;
    pid_t    pid;
    int32_t  tid, chid, scoid, coid;
    int32_t  msglen, srcmsglen, dstmsglen;
    int16_t  priority;
    int16_t  flags;
    uint32_t reserved;
};

int      ChannelCreate(unsigned flags);
int      ConnectAttach(uint32_t nd, pid_t pid, int chid, unsigned index, int flags);
int      MsgReceivePulse(int chid, void *pulse, size_t bytes, struct _msg_info *info);
int      MsgReply(rcvid_t rcvid, long status, const void *msg, size_t bytes);
uint64_t ClockCycles(void);

#endif
