/* SPDX-License-Identifier: MIT */
/* Vehicle + latency behind one PTHREAD_PRIO_INHERIT mutex, shared by safety_ctrl (QNX) and agsim.
 * The control loop calls controller_tick; command handlers call the rest from other threads. */
#ifndef AG_CONTROLLER_H
#define AG_CONTROLLER_H

#include <pthread.h>
#include <stdint.h>

#include "agentguard_proto.h"
#include "latency.h"
#include "vehicle.h"

typedef struct {
    pthread_mutex_t mu;
    vehicle_t       veh;
    latency_t       lat;
    uint64_t        ticks;
    int32_t         served_prio;   /* priority of the last client served */
    int32_t         control_prio;  /* priority of the control loop */
} controller_t;

/* 0 on success, else the pthread error. */
int  controller_init(controller_t *c, int32_t control_prio);
void controller_destroy(controller_t *c);
void controller_tick(controller_t *c, uint64_t now_ms, float dt, uint32_t lateness_us);
void controller_drive(controller_t *c, uint64_t now_ms, float speed, float steer,
                      int32_t served_prio, ag_drive_t *out);
void controller_estop(controller_t *c, const char *reason, int32_t served_prio);
void controller_scenario(controller_t *c, int kind, float dist_m, int32_t served_prio);
/* 0 on success, -1 while moving. */
int  controller_reset(controller_t *c, int32_t served_prio);
/* last_cmd_age_ms is UINT32_MAX when no command since init or RESET. */
void controller_telem(controller_t *c, uint64_t now_ms, ag_telem_t *t);

#endif
