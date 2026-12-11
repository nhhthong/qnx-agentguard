/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header (QNX SDP 8.0 <sys/syspage.h>). */
#ifndef AG_STUB_SYSPAGE_H
#define AG_STUB_SYSPAGE_H

#include <stdint.h>

struct qtime_entry {
    uint64_t cycles_per_sec;
    uint64_t nsec_tod_adjust;
};

extern struct qtime_entry *ag_stub_syspage_qtime;
#define SYSPAGE_ENTRY(e) (ag_stub_syspage_##e)

#endif
