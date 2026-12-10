/* SPDX-License-Identifier: MIT */
#include "controller.h"

#include <string.h>

int controller_init(controller_t *c, int32_t control_prio)
{
    memset(c, 0, sizeof *c);
    vehicle_init(&c->veh);
    latency_reset(&c->lat);
    c->control_prio = control_prio;

    pthread_mutexattr_t a;
    int rc = pthread_mutexattr_init(&a);
    if (rc == 0)
        rc = pthread_mutexattr_setprotocol(&a, PTHREAD_PRIO_INHERIT);
    if (rc == 0)
        rc = pthread_mutex_init(&c->mu, &a);
    pthread_mutexattr_destroy(&a);
    return rc;
}

void controller_destroy(controller_t *c)
{
    pthread_mutex_destroy(&c->mu);
}

void controller_tick(controller_t *c, uint64_t now_ms, float dt, uint32_t lateness_us)
{
    pthread_mutex_lock(&c->mu);
    latency_add(&c->lat, lateness_us);
    c->ticks++;
    vehicle_tick(&c->veh, now_ms, dt);
    pthread_mutex_unlock(&c->mu);
}

void controller_drive(controller_t *c, uint64_t now_ms, float speed, float steer,
                      int32_t served_prio, ag_drive_t *out)
{
    pthread_mutex_lock(&c->mu);
    vehicle_drive(&c->veh, now_ms, speed, steer, out);
    c->served_prio = served_prio;
    pthread_mutex_unlock(&c->mu);
    if (out)
        out->served_prio = served_prio;
}

void controller_estop(controller_t *c, const char *reason, int32_t served_prio)
{
    pthread_mutex_lock(&c->mu);
    vehicle_estop(&c->veh, reason);
    c->served_prio = served_prio;
    pthread_mutex_unlock(&c->mu);
}

void controller_scenario(controller_t *c, int kind, float dist_m, int32_t served_prio)
{
    pthread_mutex_lock(&c->mu);
    vehicle_scenario(&c->veh, kind, dist_m);
    c->served_prio = served_prio;
    pthread_mutex_unlock(&c->mu);
}

int controller_reset(controller_t *c, int32_t served_prio)
{
    pthread_mutex_lock(&c->mu);
    int rc = vehicle_reset(&c->veh);
    c->served_prio = served_prio;
    pthread_mutex_unlock(&c->mu);
    return rc;
}

void controller_telem(controller_t *c, uint64_t now_ms, ag_telem_t *t)
{
    static _Thread_local latency_t lat;   /* copied under the lock, scanned after it */
    memset(t, 0, sizeof *t);
    pthread_mutex_lock(&c->mu);
    lat = c->lat;
    const vehicle_t *v = &c->veh;
    t->v_mps = v->v;
    t->steer_deg = v->steer;
    t->target_v = v->target_v;
    t->obstacle_m = v->obstacle_m;
    t->state = vehicle_state(v, now_ms);
    t->ticks = c->ticks;
    t->clamp_count = v->clamp_count;
    if (!v->has_cmd)
        t->last_cmd_age_ms = UINT32_MAX;
    else if (now_ms <= v->last_cmd_ms)
        t->last_cmd_age_ms = 0;
    else
        t->last_cmd_age_ms = now_ms - v->last_cmd_ms > UINT32_MAX ? UINT32_MAX
                                                                  : (uint32_t)(now_ms - v->last_cmd_ms);
    t->served_prio = c->served_prio;
    t->control_prio = c->control_prio;
    pthread_mutex_unlock(&c->mu);
    t->lat_p50_us = latency_percentile(&lat, 0.50);
    t->lat_p99_us = latency_percentile(&lat, 0.99);
    t->lat_max_us = lat.max_us;
    t->deadline_misses = lat.misses;
}
