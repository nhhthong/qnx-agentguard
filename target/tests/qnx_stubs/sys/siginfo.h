/* SPDX-License-Identifier: MIT */
/* STUB for `make qnx-check` only: not the QNX header. On QNX, SIGEV_PULSE_INIT fills QNX-only
 * fields of struct sigevent (sigev_coid, sigev_priority, sigev_code); the host struct has none,
 * so here the macro maps to a declared function that type-checks the arguments. */
#ifndef AG_STUB_SIGINFO_H
#define AG_STUB_SIGINFO_H

#include <signal.h>

void ag_stub_sigev_pulse_init(struct sigevent *e, int coid, int prio, int code, int value);
#define SIGEV_PULSE_INIT(e, coid, prio, code, value) \
    ag_stub_sigev_pulse_init((e), (coid), (prio), (code), (value))

#endif
