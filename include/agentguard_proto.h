/* SPDX-License-Identifier: MIT */
/* Shared interface of QNX AgentGuard: constants, structs and devctl codes.
 * Every limit here is a compile-time constant (docs/SPEC.md, "Giao diện chung"). */
#ifndef AGENTGUARD_PROTO_H
#define AGENTGUARD_PROTO_H

#include <stdint.h>

#define AG_VEHICLE_PATH      "/dev/agentguard/vehicle"
#define AG_SPOOF_NAME        "agentguard/brake"
#define AG_TCP_PORT          7777

#define AG_SPEED_MIN_MPS     0.0f
#define AG_SPEED_MAX_MPS     15.0f
#define AG_STEER_MAX_DEG     30.0f
#define AG_ACCEL_MAX_MPS2    2.5f
#define AG_DECEL_MPS2        6.0f
#define AG_DECEL_EMERG_MPS2  9.0f
#define AG_WATCHDOG_MS       500
#define AG_AEB_TTC_S         2.0f
#define AG_AEB_MARGIN_M      5.0f
#define AG_STANDSTILL_MPS    0.05f
#define AG_PERIOD_US         10000
#define AG_DEADLINE_MISS_US  2000

typedef enum { AG_STATE_NORMAL, AG_STATE_LIMITED, AG_STATE_AEB,
               AG_STATE_WATCHDOG_STOP, AG_STATE_ESTOP } ag_state_t;

enum { AG_SCENARIO_CLEAR = 0, AG_SCENARIO_OBSTACLE = 1 };

typedef struct {            /* DRIVE: first 2 fields in, last 4 out */
    float   target_speed_mps, steer_deg;
    float   applied_speed_mps, applied_steer_deg;
    int32_t clamped;
    int32_t served_prio;    /* priority the resmgr thread ran at */
} ag_drive_t;

typedef struct { char reason[32]; } ag_estop_t;
typedef struct { uint8_t kind; uint8_t pad[3]; float dist_m; } ag_scenario_t; /* 0 clear, 1 obstacle */

typedef struct {
    float    v_mps, steer_deg, target_v, obstacle_m;   /* obstacle_m < 0: none */
    int32_t  state;
    uint32_t lat_p50_us, lat_p99_us, lat_max_us, deadline_misses;
    uint64_t ticks;
    uint32_t clamp_count, last_cmd_age_ms;
    int32_t  served_prio, control_prio;
} ag_telem_t;

#ifdef __QNX__
/* verify on QNX: __DIOTF/__DIOT/__DIOF/__DION and _DCMD_MISC from <devctl.h> */
#include <devctl.h>
#define DCMD_AG_DRIVE    __DIOTF(_DCMD_MISC, 0x41, ag_drive_t)
#define DCMD_AG_ESTOP    __DIOT(_DCMD_MISC, 0x42, ag_estop_t)
#define DCMD_AG_SCENARIO __DIOT(_DCMD_MISC, 0x43, ag_scenario_t)
#define DCMD_AG_TELEM    __DIOF(_DCMD_MISC, 0x44, ag_telem_t)
#define DCMD_AG_RESET    __DION(_DCMD_MISC, 0x45)
#else
#define DCMD_AG_DRIVE    0x41
#define DCMD_AG_ESTOP    0x42
#define DCMD_AG_SCENARIO 0x43
#define DCMD_AG_TELEM    0x44
#define DCMD_AG_RESET    0x45
#endif

#endif
