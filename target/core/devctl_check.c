/* SPDX-License-Identifier: MIT */
#include "devctl_check.h"

#include <errno.h>
#include <string.h>

int devctl_check(unsigned cmd, int writable, const void *in, size_t in_len, size_t out_cap)
{
    size_t need_in = 0, need_out = 0;
    switch (cmd) {
    case DCMD_AG_DRIVE:    need_in = need_out = sizeof(ag_drive_t); break;
    case DCMD_AG_ESTOP:    need_in = sizeof(ag_estop_t); break;
    case DCMD_AG_SCENARIO: need_in = sizeof(ag_scenario_t); break;
    case DCMD_AG_RESET:    break;
    case DCMD_AG_TELEM:    need_out = sizeof(ag_telem_t); break;
    default:               return ENOTTY;
    }
    if (cmd != DCMD_AG_TELEM && !writable)
        return EPERM;
    if (in_len < need_in)
        return EBADMSG;
    if (out_cap < need_out)
        return EINVAL;
    if (cmd == DCMD_AG_SCENARIO) {
        ag_scenario_t s;
        memcpy(&s, in, sizeof s);
        if (s.kind == AG_SCENARIO_OBSTACLE)
            return s.dist_m >= 0.0f && s.dist_m <= 1000.0f ? 0 : EINVAL;   /* false for NaN */
        if (s.kind != AG_SCENARIO_CLEAR)
            return EINVAL;
    }
    return 0;
}

int devctl_run(controller_t *c, uint64_t now_ms, unsigned cmd, int writable,
               const void *in, size_t in_len, void *out, size_t out_cap,
               int32_t served_prio, size_t *out_len)
{
    int rc = devctl_check(cmd, writable, in, in_len, out_cap);
    if (rc != 0)
        return rc;
    *out_len = 0;
    switch (cmd) {
    case DCMD_AG_DRIVE: {
        ag_drive_t d;
        memcpy(&d, in, sizeof d);              /* out may alias in */
        controller_drive(c, now_ms, d.target_speed_mps, d.steer_deg, served_prio, &d);
        memcpy(out, &d, sizeof d);
        *out_len = sizeof d;
        return 0;
    }
    case DCMD_AG_ESTOP: {
        ag_estop_t e;
        memcpy(&e, in, sizeof e);
        e.reason[sizeof e.reason - 1] = '\0';  /* client may send no terminator */
        controller_estop(c, e.reason, served_prio);
        return 0;
    }
    case DCMD_AG_SCENARIO: {
        ag_scenario_t s;
        memcpy(&s, in, sizeof s);
        controller_scenario(c, s.kind, s.dist_m, served_prio);
        return 0;
    }
    case DCMD_AG_RESET:
        return controller_reset(c, served_prio) == 0 ? 0 : EBUSY;
    default: {                                 /* DCMD_AG_TELEM: the only one left */
        ag_telem_t t;
        controller_telem(c, now_ms, &t);
        memcpy(out, &t, sizeof t);
        *out_len = sizeof t;
        return 0;
    }
    }
}
