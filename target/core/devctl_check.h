/* SPDX-License-Identifier: MIT */
/* devctl requests on /dev/agentguard/vehicle: validation and dispatch to the controller
 * (docs/SPEC.md, "Lệnh devctl"). Portable; the QNX io_devctl handler only maps its message
 * onto these calls and replies with the returned errno. */
#ifndef AG_DEVCTL_CHECK_H
#define AG_DEVCTL_CHECK_H

#include <stddef.h>
#include <stdint.h>

#include "controller.h"

/* 0 when the request may run, else the errno to return, checked in this order:
 * ENOTTY unknown cmd; EPERM write command without write access; EBADMSG in_len shorter than
 * the command's struct; EINVAL reply buffer (out_cap) too small, or SCENARIO kind/distance out
 * of range. `in` must hold in_len bytes (may be NULL when in_len is 0). Does not check RESET
 * standstill: that needs the vehicle state, see devctl_run. */
int devctl_check(unsigned cmd, int writable, const void *in, size_t in_len, size_t out_cap);

/* devctl_check, then the controller call. `out` may alias `in`. On success *out_len is the
 * number of reply bytes written to out. RESET while moving returns EBUSY. */
int devctl_run(controller_t *c, uint64_t now_ms, unsigned cmd, int writable,
               const void *in, size_t in_len, void *out, size_t out_cap,
               int32_t served_prio, size_t *out_len);

#endif
