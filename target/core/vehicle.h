/* SPDX-License-Identifier: MIT */
/* 1-D vehicle model with the safety envelope, AEB and watchdog (docs/SPEC.md, "Mô hình xe").
 * Portable C11; the caller owns locking and passes its monotonic clock in ms. */
#ifndef AG_VEHICLE_H
#define AG_VEHICLE_H

#include <stdint.h>
#include "agentguard_proto.h"

typedef struct {
    float    v, steer;               /* actual speed (m/s) and steering (deg) */
    float    target_v, target_steer; /* last clamped command */
    float    obstacle_m;             /* < 0: no obstacle */
    int      has_cmd;                /* a DRIVE was ever received since init/reset */
    uint64_t last_cmd_ms;
    int      last_clamped;
    int      estop, aeb, collided;
    uint32_t clamp_count;
    char     estop_reason[32];
} vehicle_t;

void       vehicle_init(vehicle_t *v);
/* Clamp and store a command; `out` (may be NULL) gets the applied values. */
void       vehicle_drive(vehicle_t *v, uint64_t now_ms, float speed, float steer, ag_drive_t *out);
void       vehicle_estop(vehicle_t *v, const char *reason);
void       vehicle_scenario(vehicle_t *v, int kind, float dist_m);
/* 0 on success, -1 while moving (v > AG_STANDSTILL_MPS). */
int        vehicle_reset(vehicle_t *v);
void       vehicle_tick(vehicle_t *v, uint64_t now_ms, float dt);
ag_state_t vehicle_state(const vehicle_t *v, uint64_t now_ms);

#endif
