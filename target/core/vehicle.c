/* SPDX-License-Identifier: MIT */
#include "vehicle.h"

#include <math.h>
#include <string.h>

static float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static float finite_or_zero(float x)
{
    return isfinite(x) ? x : 0.0f;
}

static int watchdog(const vehicle_t *v, uint64_t now_ms)
{
    /* A command stamped after the tick's clock reading is fresh, not 2^64 ms old. */
    return !v->has_cmd || (now_ms > v->last_cmd_ms && now_ms - v->last_cmd_ms > AG_WATCHDOG_MS);
}

void vehicle_init(vehicle_t *v)
{
    memset(v, 0, sizeof *v);
    v->obstacle_m = -1.0f;
}

void vehicle_drive(vehicle_t *v, uint64_t now_ms, float speed, float steer, ag_drive_t *out)
{
    speed = finite_or_zero(speed);
    steer = finite_or_zero(steer);
    float s = clampf(speed, AG_SPEED_MIN_MPS, AG_SPEED_MAX_MPS);
    float st = clampf(steer, -AG_STEER_MAX_DEG, AG_STEER_MAX_DEG);
    v->last_clamped = (s != speed || st != steer);
    if (v->last_clamped)
        v->clamp_count++;
    v->target_v = s;
    v->target_steer = st;
    v->has_cmd = 1;
    v->last_cmd_ms = now_ms;
    if (out) {
        out->applied_speed_mps = s;
        out->applied_steer_deg = st;
        out->clamped = v->last_clamped;
    }
}

void vehicle_estop(vehicle_t *v, const char *reason)
{
    v->estop = 1;
    strncpy(v->estop_reason, reason ? reason : "operator", sizeof v->estop_reason - 1);
    v->estop_reason[sizeof v->estop_reason - 1] = '\0';
}

void vehicle_scenario(vehicle_t *v, int kind, float dist_m)
{
    if (kind == AG_SCENARIO_OBSTACLE) {
        v->obstacle_m = dist_m;
        v->collided = 0;
    } else {
        v->obstacle_m = -1.0f;
        v->aeb = 0;   /* AEB is released only by clearing the obstacle or RESET */
    }
}

int vehicle_reset(vehicle_t *v)
{
    if (v->v > AG_STANDSTILL_MPS)
        return -1;
    v->estop = 0;
    v->estop_reason[0] = '\0';
    v->aeb = 0;
    v->target_v = 0.0f;
    v->target_steer = 0.0f;
    v->has_cmd = 0;
    v->last_clamped = 0;
    return 0;
}

void vehicle_tick(vehicle_t *v, uint64_t now_ms, float dt)
{
    if (!(dt > 0.0f) || !isfinite(dt))   /* a bad step (0, negative, NaN, inf) would put NaN into v */
        return;
    int wd = watchdog(v, now_ms);                                   /* step 1 */
    float desired = (v->estop || wd) ? 0.0f : v->target_v;          /* step 2 */

    /* Step 3. The spec arms AEB above 0.05 m/s; any motion arms it here (I-1): a car creeping at
     * 0.04 m/s used to reach the obstacle. Nothing else changes: a car at rest never arms. */
    if (v->obstacle_m >= 0.0f && v->v > 0.0f) {
        float d = v->obstacle_m;
        float brake_dist = v->v * v->v / (2.0f * AG_DECEL_MPS2) + AG_AEB_MARGIN_M;
        if (d < brake_dist || d / v->v < AG_AEB_TTC_S)
            v->aeb = 1;                                             /* step 4: latched */
    }

    float a;                                                        /* step 5 */
    if (v->estop || v->aeb)
        a = -AG_DECEL_EMERG_MPS2;
    else
        a = clampf((desired - v->v) / dt, -AG_DECEL_MPS2, AG_ACCEL_MAX_MPS2);

    v->v = clampf(v->v + a * dt, AG_SPEED_MIN_MPS, AG_SPEED_MAX_MPS); /* step 6 */
    v->steer = wd ? 0.0f : v->target_steer;
    if (v->obstacle_m >= 0.0f) {
        v->obstacle_m -= v->v * dt;
        if (v->obstacle_m <= 0.0f) {
            v->obstacle_m = 0.0f;
            if (v->v > 0.0f)
                v->collided = 1;
        }
    }
}

ag_state_t vehicle_state(const vehicle_t *v, uint64_t now_ms)          /* step 7 */
{
    if (v->estop) return AG_STATE_ESTOP;
    if (v->aeb) return AG_STATE_AEB;
    if (watchdog(v, now_ms)) return AG_STATE_WATCHDOG_STOP;
    if (v->last_clamped) return AG_STATE_LIMITED;
    return AG_STATE_NORMAL;
}
