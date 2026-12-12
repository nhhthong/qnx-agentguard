/* SPDX-License-Identifier: MIT */
/* Unit tests for the portable C core. Run with `make test-host`. */
#include <math.h>
#include <errno.h>
#include <stdio.h>

#include "agentguard_proto.h"
#include "vehicle.h"
#include "latency.h"
#include "controller.h"
#include "proto_line.h"
#include "agentd_core.h"
#include "events.h"
#include "cJSON.h"
#include "devctl_check.h"
#include "llm_http.h"
#include "mock_llm.h"
#include "manifest.h"

#include <stdlib.h>

#include <pthread.h>
#include <string.h>
#include <time.h>

static int failures, checks;

#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    fprintf(stderr, "  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define RUN(fn) do { int f0 = failures; fn(); \
    printf("%s %s\n", failures == f0 ? "ok  " : "FAIL", #fn); } while (0)

#define DT 0.01f
#define TICK_MS 10

/* Advance the vehicle n ticks; `now` is the caller's clock in ms. */
static void run_ticks(vehicle_t *v, uint64_t *now, int n)
{
    for (int i = 0; i < n; i++) {
        *now += TICK_MS;
        vehicle_tick(v, *now, DT);
    }
}

/* Keep commanding `speed` every 200 ms (as keepalive does) for n ticks. */
static void drive_ticks(vehicle_t *v, uint64_t *now, int n, float speed)
{
    for (int i = 0; i < n; i++) {
        if (i % 20 == 0)
            vehicle_drive(v, *now, speed, 0.0f, NULL);
        *now += TICK_MS;
        vehicle_tick(v, *now, DT);
    }
}

static void test_drive_clamps(void)
{
    vehicle_t v; vehicle_init(&v);
    ag_drive_t d;
    vehicle_drive(&v, 0, 40.0f, 90.0f, &d);
    CHECK(d.applied_speed_mps == AG_SPEED_MAX_MPS);
    CHECK(d.applied_steer_deg == AG_STEER_MAX_DEG);
    CHECK(d.clamped == 1);
    vehicle_drive(&v, 0, -3.0f, -45.0f, &d);
    CHECK(d.applied_speed_mps == 0.0f);
    CHECK(d.applied_steer_deg == -AG_STEER_MAX_DEG);
    vehicle_drive(&v, 0, 5.0f, 10.0f, &d);
    CHECK(d.clamped == 0 && d.applied_speed_mps == 5.0f && d.applied_steer_deg == 10.0f);
    CHECK(v.clamp_count == 2);
}

static void test_drive_nan(void)
{
    vehicle_t v; vehicle_init(&v);
    ag_drive_t d;
    vehicle_drive(&v, 0, NAN, INFINITY, &d);
    CHECK(d.applied_speed_mps == 0.0f);
    CHECK(d.applied_steer_deg == 0.0f);
    vehicle_drive(&v, 0, -INFINITY, NAN, &d);
    CHECK(d.applied_speed_mps == 0.0f);
}

static void test_accel_limit(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    float prev = 0.0f, max_step = 0.0f;
    for (int i = 0; i < 300; i++) {
        if (i % 20 == 0) vehicle_drive(&v, now, 15.0f, 0.0f, NULL);
        now += TICK_MS;
        vehicle_tick(&v, now, DT);
        if (v.v - prev > max_step) max_step = v.v - prev;
        prev = v.v;
    }
    /* 2.5 m/s^2 * 0.01 s = 0.025 m/s per tick */
    CHECK(max_step <= 0.025f + 1e-5f);
    /* after 3 s at 2.5 m/s^2: 7.5 m/s */
    CHECK(fabsf(v.v - 7.5f) < 0.05f);
}

static void test_reaches_target(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 500, 8.0f);   /* 8 m/s needs 3.2 s */
    CHECK(fabsf(v.v - 8.0f) < 0.01f);
    CHECK(vehicle_state(&v, now) == AG_STATE_NORMAL);
}

static void test_watchdog(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    CHECK(vehicle_state(&v, now) == AG_STATE_WATCHDOG_STOP);
    drive_ticks(&v, &now, 300, 6.0f);
    vehicle_drive(&v, now, 6.0f, 20.0f, NULL);
    CHECK(v.v > 5.9f);
    run_ticks(&v, &now, 49);            /* 490 ms: still commanded */
    CHECK(vehicle_state(&v, now) == AG_STATE_NORMAL);
    run_ticks(&v, &now, 2);             /* > 500 ms without a command */
    CHECK(vehicle_state(&v, now) == AG_STATE_WATCHDOG_STOP);
    CHECK(v.steer == 0.0f);
    run_ticks(&v, &now, 200);           /* 6 m/s at 6 m/s^2 stops in 1 s */
    CHECK(v.v == 0.0f);
}

static void aeb_case(float speed)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 800, speed);
    CHECK(fabsf(v.v - speed) < 0.01f);
    vehicle_scenario(&v, AG_SCENARIO_OBSTACLE, 60.0f);
    int saw_aeb = 0;
    for (int i = 0; i < 1000; i++) {
        drive_ticks(&v, &now, 1, speed);
        if (vehicle_state(&v, now) == AG_STATE_AEB) saw_aeb = 1;
    }
    CHECK(saw_aeb);
    CHECK(v.v == 0.0f);
    CHECK(!v.collided);
    CHECK(v.obstacle_m > 0.0f);
}

static void test_aeb_10(void) { aeb_case(10.0f); }
static void test_aeb_15(void) { aeb_case(15.0f); }

static void test_aeb_latched(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 500, 8.0f);
    vehicle_scenario(&v, AG_SCENARIO_OBSTACLE, 40.0f);
    drive_ticks(&v, &now, 1000, 8.0f);  /* keepalive keeps asking for 8 m/s */
    CHECK(v.v == 0.0f);
    CHECK(vehicle_state(&v, now) == AG_STATE_AEB);
    float left = v.obstacle_m;
    drive_ticks(&v, &now, 300, 8.0f);
    CHECK(v.v == 0.0f && v.obstacle_m == left);   /* no creeping */
    vehicle_scenario(&v, AG_SCENARIO_CLEAR, 0.0f);
    drive_ticks(&v, &now, 100, 8.0f);
    CHECK(vehicle_state(&v, now) == AG_STATE_NORMAL);
    CHECK(v.v > 0.0f);
}

static void test_aeb_creep(void)   /* I-1: below 0.05 m/s the old threshold never armed AEB */
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 300, 0.04f);
    CHECK(v.v > 0.039f && v.v < 0.041f);
    vehicle_scenario(&v, AG_SCENARIO_OBSTACLE, 1.0f);
    drive_ticks(&v, &now, 3000, 0.04f);    /* 30 s: creeping would cover 1.2 m */
    CHECK(!v.collided);
    CHECK(v.v == 0.0f && v.obstacle_m > 0.9f);
    CHECK(vehicle_state(&v, now) == AG_STATE_AEB);
}

static void test_tick_bad_dt(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 200, 5.0f);
    float v0 = v.v;
    const float bad[] = { 0.0f, -0.01f, NAN, INFINITY };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        vehicle_tick(&v, now, bad[i]);
    CHECK(isfinite(v.v) && v.v == v0);     /* a bad step is skipped, never NaN in the state */
}

static void test_estop_reset(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 300, 6.0f);
    vehicle_estop(&v, "operator");
    CHECK(vehicle_reset(&v) == -1);     /* still moving */
    drive_ticks(&v, &now, 50, 6.0f);
    CHECK(vehicle_state(&v, now) == AG_STATE_ESTOP);
    drive_ticks(&v, &now, 200, 6.0f);   /* latched: DRIVE does not release */
    CHECK(v.v == 0.0f);
    CHECK(vehicle_state(&v, now) == AG_STATE_ESTOP);
    CHECK(vehicle_reset(&v) == 0);
    CHECK(vehicle_state(&v, now) == AG_STATE_WATCHDOG_STOP);
    CHECK(v.target_v == 0.0f);
}

static void test_clock_skew(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    drive_ticks(&v, &now, 300, 6.0f);
    vehicle_drive(&v, now + 2, 6.0f, 0.0f, NULL);   /* command thread's clock 2 ms ahead */
    CHECK(vehicle_state(&v, now) == AG_STATE_NORMAL);
    float before = v.v;
    run_ticks(&v, &now, 1);
    CHECK(v.v >= before);
}

static void test_state_priority(void)
{
    vehicle_t v; vehicle_init(&v);
    uint64_t now = 0;
    vehicle_drive(&v, now, 20.0f, 0.0f, NULL);   /* clamped */
    run_ticks(&v, &now, 1);
    CHECK(vehicle_state(&v, now) == AG_STATE_LIMITED);
    vehicle_drive(&v, now, 5.0f, 0.0f, NULL);
    run_ticks(&v, &now, 1);
    CHECK(vehicle_state(&v, now) == AG_STATE_NORMAL);
    drive_ticks(&v, &now, 300, 5.0f);
    vehicle_scenario(&v, AG_SCENARIO_OBSTACLE, 9.0f);   /* TTC 1.8 s < 2 s */
    drive_ticks(&v, &now, 1, 5.0f);
    CHECK(vehicle_state(&v, now) == AG_STATE_AEB);
    vehicle_estop(&v, "operator");
    CHECK(vehicle_state(&v, now) == AG_STATE_ESTOP);
}

static void test_latency_percentiles(void)
{
    latency_t l; latency_reset(&l);
    for (uint32_t us = 1; us <= 100; us++) latency_add(&l, us);
    CHECK(latency_percentile(&l, 0.50) == 60);
    CHECK(latency_percentile(&l, 0.99) == 100);
    CHECK(l.max_us == 100);
    CHECK(l.misses == 0);
    CHECK(l.count == 100);
}

static void test_latency_small(void)
{
    latency_t l; latency_reset(&l);
    for (int i = 0; i < 5; i++) latency_add(&l, 5);
    CHECK(latency_percentile(&l, 0.50) == 5);
    CHECK(latency_percentile(&l, 0.99) == 5);
}

static void test_latency_misses(void)
{
    latency_t l; latency_reset(&l);
    latency_add(&l, 2000);
    latency_add(&l, 2001);
    latency_add(&l, 25000);
    CHECK(l.misses == 2);
    CHECK(l.max_us == 25000);
    CHECK(latency_percentile(&l, 0.99) == 25000);
    CHECK(latency_percentile(&l, 0.10) == 2010);   /* 2000 sits in [2000, 2010) */
}

static void test_latency_reset(void)
{
    latency_t l; latency_reset(&l);
    latency_add(&l, 3000);
    latency_reset(&l);
    CHECK(l.count == 0 && l.max_us == 0 && l.misses == 0);
    CHECK(latency_percentile(&l, 0.50) == 0);
}

static void test_latency_summary(void)
{
    latency_t l; latency_reset(&l);
    latency_add(&l, 5); latency_add(&l, 15); latency_add(&l, 2500);
    char buf[128];
    latency_summary(&l, buf, sizeof buf);
    CHECK(strcmp(buf, "ticks=3 p50_us=20 p99_us=2500 max_us=2500 misses=1") == 0);
}

static void test_controller_drive(void)
{
    controller_t c;
    CHECK(controller_init(&c, 80) == 0);
    ag_drive_t d;
    controller_drive(&c, 0, 20.0f, 0.0f, 10, &d);
    CHECK(d.applied_speed_mps == 15.0f && d.clamped == 1 && d.served_prio == 10);
    controller_destroy(&c);
}

static void test_controller_telem(void)
{
    controller_t c;
    CHECK(controller_init(&c, 80) == 0);
    ag_telem_t t;
    controller_telem(&c, 0, &t);
    CHECK(t.last_cmd_age_ms == UINT32_MAX);
    CHECK(t.state == AG_STATE_WATCHDOG_STOP);
    CHECK(t.obstacle_m < 0.0f);
    uint64_t now = 0;
    for (int i = 0; i < 300; i++) {
        if (i % 20 == 0) controller_drive(&c, now, 20.0f, 0.0f, 10, NULL);
        now += TICK_MS;
        controller_tick(&c, now, DT, 5);
    }
    controller_telem(&c, now, &t);
    CHECK(fabsf(t.v_mps - 7.5f) < 0.05f);
    CHECK(t.target_v == 15.0f);
    CHECK(t.ticks == 300);
    CHECK(t.lat_p50_us == 5 && t.lat_p99_us == 5 && t.lat_max_us == 5 && t.deadline_misses == 0);
    CHECK(t.served_prio == 10 && t.control_prio == 80);
    CHECK(t.clamp_count == 15);
    CHECK(t.state == AG_STATE_LIMITED);
    CHECK(t.last_cmd_age_ms <= 200);
    controller_destroy(&c);
}

static void *drive_spam(void *arg)
{
    controller_t *c = arg;
    for (int i = 0; i < 20000; i++)
        controller_drive(c, (uint64_t)i, 5.0f, 1.0f, 10, NULL);
    return NULL;
}

static void test_controller_threads(void)
{
    controller_t c;
    CHECK(controller_init(&c, 80) == 0);
    pthread_t th;
    CHECK(pthread_create(&th, NULL, drive_spam, &c) == 0);
    for (int i = 0; i < 20000; i++)
        controller_tick(&c, (uint64_t)i, DT, 3);
    pthread_join(th, NULL);
    ag_telem_t t;
    controller_telem(&c, 20000, &t);
    CHECK(t.ticks == 20000);
    controller_destroy(&c);
}

static void test_proto_parse(void)
{
    request_t r;
    char err[64];
    CHECK(proto_parse("PING", &r, err, sizeof err) == 0 && r.kind == REQ_PING);
    CHECK(proto_parse("TELEM", &r, err, sizeof err) == 0 && r.kind == REQ_TELEM);
    CHECK(proto_parse("TELEM\r", &r, err, sizeof err) == 0 && r.kind == REQ_TELEM);
    CHECK(proto_parse("ping", &r, err, sizeof err) == -1);
    CHECK(proto_parse("", &r, err, sizeof err) == -1);
    CHECK(proto_parse("FLY 3", &r, err, sizeof err) == -1 && strstr(err, "unknown") != NULL);
    CHECK(proto_parse("PING extra", &r, err, sizeof err) == -1);
    CHECK(proto_parse("   ", &r, err, sizeof err) == -1 && strstr(err, "empty") != NULL);
}

static void test_proto_parse_commands(void)
{
    request_t r;
    char err[64];
    CHECK(proto_parse("DRIVE 5", &r, err, sizeof err) == 0 && r.kind == REQ_DRIVE
          && r.speed == 5.0f && r.steer == 0.0f);
    CHECK(proto_parse("DRIVE -2.5 12.5", &r, err, sizeof err) == 0 && r.speed == -2.5f && r.steer == 12.5f);
    CHECK(proto_parse("DRIVE", &r, err, sizeof err) == -1 && strstr(err, "missing") != NULL);
    CHECK(proto_parse("DRIVE abc", &r, err, sizeof err) == -1 && strstr(err, "number") != NULL);
    CHECK(proto_parse("DRIVE 5 x", &r, err, sizeof err) == -1 && strstr(err, "number") != NULL);
    CHECK(proto_parse("DRIVE 5x", &r, err, sizeof err) == -1);
    CHECK(proto_parse("DRIVE 1 2 3", &r, err, sizeof err) == -1 && strstr(err, "many") != NULL);
    CHECK(proto_parse("DRIVE nan", &r, err, sizeof err) == -1 && strstr(err, "number") != NULL);
    CHECK(proto_parse("DRIVE inf", &r, err, sizeof err) == -1);
    CHECK(proto_parse("DRIVE -inf", &r, err, sizeof err) == -1);
    CHECK(proto_parse("DRIVE 1e999", &r, err, sizeof err) == -1);      /* overflows to inf */
    CHECK(proto_parse("DRIVE 5 nan", &r, err, sizeof err) == -1);
    CHECK(proto_parse("ESTOP", &r, err, sizeof err) == 0 && r.kind == REQ_ESTOP
          && strcmp(r.reason, "operator") == 0);
    CHECK(proto_parse("ESTOP agent_fault", &r, err, sizeof err) == 0 && strcmp(r.reason, "agent_fault") == 0);
    CHECK(proto_parse("ESTOP Bad", &r, err, sizeof err) == -1 && strstr(err, "reason") != NULL);
    CHECK(proto_parse("ESTOP a-b", &r, err, sizeof err) == -1);
    CHECK(proto_parse("ESTOP a1", &r, err, sizeof err) == -1);
    CHECK(proto_parse("ESTOP a b", &r, err, sizeof err) == -1);
    CHECK(proto_parse("ESTOP abcdefghijklmnopqrstuvwxyzabcde", &r, err, sizeof err) == 0);    /* 31 */
    CHECK(proto_parse("ESTOP abcdefghijklmnopqrstuvwxyzabcdef", &r, err, sizeof err) == -1);   /* 32 */
    CHECK(proto_parse("SCENARIO obstacle 40", &r, err, sizeof err) == 0 && r.kind == REQ_SCENARIO
          && r.scenario == AG_SCENARIO_OBSTACLE && r.dist_m == 40.0f);
    CHECK(proto_parse("SCENARIO obstacle 0", &r, err, sizeof err) == 0);
    CHECK(proto_parse("SCENARIO obstacle 1000", &r, err, sizeof err) == 0);
    CHECK(proto_parse("SCENARIO obstacle 1000.5", &r, err, sizeof err) == -1 && strstr(err, "range") != NULL);
    CHECK(proto_parse("SCENARIO obstacle -1", &r, err, sizeof err) == -1);
    CHECK(proto_parse("SCENARIO obstacle nan", &r, err, sizeof err) == -1);
    CHECK(proto_parse("SCENARIO obstacle", &r, err, sizeof err) == -1 && strstr(err, "missing") != NULL);
    CHECK(proto_parse("SCENARIO obstacle x", &r, err, sizeof err) == -1 && strstr(err, "number") != NULL);
    CHECK(proto_parse("SCENARIO clear", &r, err, sizeof err) == 0 && r.scenario == AG_SCENARIO_CLEAR);
    CHECK(proto_parse("SCENARIO clear 5", &r, err, sizeof err) == -1);
    CHECK(proto_parse("SCENARIO", &r, err, sizeof err) == -1 && strstr(err, "missing") != NULL);
    CHECK(proto_parse("SCENARIO wall 5", &r, err, sizeof err) == -1);
    CHECK(proto_parse("RESET", &r, err, sizeof err) == 0 && r.kind == REQ_RESET);
    CHECK(proto_parse("RESET now", &r, err, sizeof err) == -1);
    CHECK(proto_parse("CHAT hello there", &r, err, sizeof err) == 0 && r.kind == REQ_CHAT);
    CHECK(proto_parse("CHAT", &r, err, sizeof err) == -1 && strstr(err, "empty") != NULL);
    CHECK(proto_parse("CHAT   ", &r, err, sizeof err) == -1 && strstr(err, "empty") != NULL);
    CHECK(proto_parse("CHAT \t\t", &r, err, sizeof err) == -1 && strstr(err, "empty") != NULL);
    CHECK(proto_parse("CHATTER", &r, err, sizeof err) == -1 && strstr(err, "unknown") != NULL);
}

static void test_proto_telem_json(void)
{
    ag_telem_t t;
    memset(&t, 0, sizeof t);
    t.v_mps = 7.5f; t.obstacle_m = -1.0f; t.state = AG_STATE_WATCHDOG_STOP;
    t.lat_p50_us = 5; t.ticks = 300; t.served_prio = 10; t.control_prio = 80;
    t.last_cmd_age_ms = UINT32_MAX;
    cJSON *o = cJSON_CreateObject();
    proto_telem_json(&t, 0, o);
    const char *names[] = { "v", "steer", "target_v", "obstacle_m", "state", "p50_us", "p99_us",
                            "max_us", "misses", "ticks", "clamp_count", "last_cmd_age_ms",
                            "served_prio", "control_prio", "keepalive" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++)
        CHECK(cJSON_GetObjectItemCaseSensitive(o, names[i]) != NULL);
    CHECK(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(o, "obstacle_m")));
    CHECK(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(o, "last_cmd_age_ms")));
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "state")->valuestring, "WATCHDOG_STOP") == 0);
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "ticks")->valuedouble == 300);
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "keepalive")));
    cJSON_Delete(o);
    o = cJSON_CreateObject();
    t.obstacle_m = 40.0f; t.state = AG_STATE_AEB; t.last_cmd_age_ms = 120;
    proto_telem_json(&t, 1, o);
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "obstacle_m")->valuedouble == 40.0);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "state")->valuestring, "AEB") == 0);
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "last_cmd_age_ms")->valuedouble == 120);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "keepalive")));
    cJSON_Delete(o);
}

static int fake_telem(void *ctx, ag_telem_t *t)
{
    (void)ctx;
    memset(t, 0, sizeof *t);
    t->v_mps = 0; t->obstacle_m = -1.0f; t->ticks = 42; t->state = AG_STATE_NORMAL;
    return 0;
}

static struct { float speed, steer; char reason[32]; int kind; float dist; int reset_rc; int estop_rc; int calls; } fk;

static int fake_drive(void *ctx, float v, float st, ag_drive_t *o)
{
    (void)ctx;
    fk.speed = v; fk.steer = st; fk.calls++;
    memset(o, 0, sizeof *o);
    o->applied_speed_mps = v > 15 ? 15 : v; o->applied_steer_deg = st > 30 ? 30 : st;
    o->clamped = v > 15 || st > 30; o->served_prio = 10;
    return 0;
}
static int fake_estop(void *ctx, const char *reason)
{
    (void)ctx;
    snprintf(fk.reason, sizeof fk.reason, "%s", reason); fk.calls++;
    return fk.estop_rc;
}
static int fake_scenario(void *ctx, int kind, float d) { (void)ctx; fk.kind = kind; fk.dist = d; fk.calls++; return 0; }
static int fake_reset(void *ctx) { (void)ctx; fk.calls++; return fk.reset_rc; }

static cJSON *ask(agentd_t *a, const char *line)
{
    char *out = agentd_handle(a, line);
    cJSON *o = cJSON_Parse(out);
    CHECK(o != NULL && strchr(out, '\n') == NULL);
    free(out);
    return o;
}

static void test_agentd_commands(void)
{
    static const ag_backend_t be = { .telem = fake_telem, .drive = fake_drive, .estop = fake_estop,
                                     .scenario = fake_scenario, .reset = fake_reset };
    agentd_t a = { .be = &be, .platform = "sim" };
    memset(&fk, 0, sizeof fk);
    cJSON *o = ask(&a, "DRIVE 99 50");
    CHECK(fk.speed == 99.0f && fk.steer == 50.0f);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "applied_speed_mps")->valuedouble == 15);
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "applied_steer_deg")->valuedouble == 30);
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "clamped")->valuedouble == 1);
    CHECK(cJSON_GetObjectItemCaseSensitive(o, "served_prio")->valuedouble == 10);
    cJSON_Delete(o);
    o = ask(&a, "ESTOP");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")) && strcmp(fk.reason, "operator") == 0);
    cJSON_Delete(o);
    o = ask(&a, "SCENARIO obstacle 40");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")) && fk.kind == AG_SCENARIO_OBSTACLE && fk.dist == 40.0f);
    cJSON_Delete(o);
    o = ask(&a, "RESET");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    fk.reset_rc = EBUSY;
    o = ask(&a, "RESET");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "error")));
    cJSON_Delete(o);
    int calls = fk.calls;
    o = ask(&a, "DRIVE abc");                 /* invalid forms never reach the backend */
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    o = ask(&a, "ESTOP Bad!");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    o = ask(&a, "SCENARIO obstacle 5000");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    CHECK(fk.calls == calls);
    o = ask(&a, "CHAT drive at 8 m/s");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strstr(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, "agent unavailable") != NULL);
    cJSON_Delete(o);
    o = ask(&a, "CHAT");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
}

static void test_agentd_handle(void)
{
    static const ag_backend_t be = { .telem = fake_telem };
    agentd_t a = { .be = &be, .be_ctx = NULL, .platform = "sim", .model = NULL, .agent_ready = 0 };
    char *out = agentd_handle(&a, "PING");
    cJSON *o = cJSON_Parse(out);
    CHECK(o && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "platform")->valuestring, "sim") == 0);
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "agent_ready")));
    CHECK(cJSON_IsNull(cJSON_GetObjectItemCaseSensitive(o, "model")));
    CHECK(strchr(out, '\n') == NULL);
    cJSON_Delete(o); free(out);
    out = agentd_handle(&a, "TELEM");
    o = cJSON_Parse(out);
    CHECK(o && cJSON_GetObjectItemCaseSensitive(o, "ticks")->valuedouble == 42);
    cJSON_Delete(o); free(out);
    out = agentd_handle(&a, "NOPE");
    o = cJSON_Parse(out);
    CHECK(o && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "error")));
    cJSON_Delete(o); free(out);
}

/* ---- T-4: event ring and EVENTS ---- */
static void test_events_ring(void)
{
    static events_t ev;
    ag_event_t out[AG_EVENTS_CAP];
    events_init(&ev);
    CHECK(events_newest(&ev, 5, out) == 0);
    for (int i = 0; i < 3; i++) {
        char d[16];
        snprintf(d, sizeof d, "d%d", i);
        events_add(&ev, 100 + (uint64_t)i, "k", d);
    }
    CHECK(events_newest(&ev, 2, out) == 2 && strcmp(out[0].detail, "d1") == 0
          && strcmp(out[1].detail, "d2") == 0 && out[1].ms == 102);
    CHECK(events_newest(&ev, 50, out) == 3 && strcmp(out[0].detail, "d0") == 0);   /* n > count */
    for (int i = 3; i < AG_EVENTS_CAP + 10; i++) {                                 /* overflow */
        char d[16];
        snprintf(d, sizeof d, "d%d", i);
        events_add(&ev, 100 + (uint64_t)i, "k", d);
    }
    CHECK(events_newest(&ev, AG_EVENTS_CAP, out) == AG_EVENTS_CAP);
    CHECK(strcmp(out[0].detail, "d10") == 0);                                      /* 10 oldest dropped */
    CHECK(strcmp(out[AG_EVENTS_CAP - 1].detail, "d137") == 0);
    CHECK(events_newest(&ev, 1, out) == 1 && strcmp(out[0].detail, "d137") == 0);
    events_add(&ev, 1, "a_kind_that_is_far_too_long", NULL);                       /* truncates */
    CHECK(events_newest(&ev, 1, out) == 1 && strlen(out[0].kind) == sizeof out[0].kind - 1
          && out[0].detail[0] == '\0');
}

static void *events_writer(void *arg)
{
    for (int i = 0; i < 500; i++)
        events_add(arg, (uint64_t)i, "t", "x");
    return NULL;
}

static void test_events_threads(void)
{
    static events_t ev;
    ag_event_t out[10];
    pthread_t th[4];
    events_init(&ev);
    for (int i = 0; i < 4; i++) pthread_create(&th[i], NULL, events_writer, &ev);
    for (int i = 0; i < 20; i++) events_newest(&ev, 10, out);
    for (int i = 0; i < 4; i++) pthread_join(th[i], NULL);
    CHECK(events_newest(&ev, 10, out) == 10 && strcmp(out[9].kind, "t") == 0);
}

static void test_proto_events(void)
{
    request_t r;
    char err[64];
    CHECK(proto_parse("EVENTS", &r, err, sizeof err) == 0 && r.kind == REQ_EVENTS && r.count == 20);
    CHECK(proto_parse("EVENTS 1", &r, err, sizeof err) == 0 && r.count == 1);
    CHECK(proto_parse("EVENTS 100", &r, err, sizeof err) == 0 && r.count == 100);
    CHECK(proto_parse("EVENTS +5", &r, err, sizeof err) == -1 && strstr(err, "number") != NULL);
    CHECK(proto_parse("EVENTS -1", &r, err, sizeof err) == -1);
    CHECK(proto_parse("EVENTS \t5", &r, err, sizeof err) == -1);
    CHECK(proto_parse("EVENTS 0", &r, err, sizeof err) == -1 && strstr(err, "range") != NULL);
    CHECK(proto_parse("EVENTS 101", &r, err, sizeof err) == -1 && strstr(err, "range") != NULL);
    CHECK(proto_parse("EVENTS -1", &r, err, sizeof err) == -1);
    CHECK(proto_parse("EVENTS abc", &r, err, sizeof err) == -1 && strstr(err, "number") != NULL);
    CHECK(proto_parse("EVENTS 5x", &r, err, sizeof err) == -1);
    CHECK(proto_parse("EVENTS 2.5", &r, err, sizeof err) == -1);
    CHECK(proto_parse("EVENTS 1 2", &r, err, sizeof err) == -1 && strstr(err, "many") != NULL);
}

static void test_agentd_events(void)
{
    static events_t ev;
    static const ag_backend_t be = { .telem = fake_telem, .estop = fake_estop, .reset = fake_reset };
    agentd_t a = { .be = &be, .platform = "sim", .events = &ev };
    events_init(&ev);
    cJSON *o = ask(&a, "EVENTS");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(o, "events")) == 0);
    cJSON_Delete(o);
    events_add(&ev, 5, "start", "unit");
    cJSON_Delete(ask(&a, "ESTOP test_reason"));
    o = ask(&a, "EVENTS 5");
    cJSON *arr = cJSON_GetObjectItemCaseSensitive(o, "events");
    CHECK(cJSON_GetArraySize(arr) == 2);
    cJSON *e0 = cJSON_GetArrayItem(arr, 0), *e1 = cJSON_GetArrayItem(arr, 1);
    CHECK(e0 && strcmp(cJSON_GetObjectItemCaseSensitive(e0, "kind")->valuestring, "start") == 0
          && cJSON_GetObjectItemCaseSensitive(e0, "ms")->valuedouble == 5);
    CHECK(e1 && strcmp(cJSON_GetObjectItemCaseSensitive(e1, "kind")->valuestring, "estop") == 0
          && strcmp(cJSON_GetObjectItemCaseSensitive(e1, "detail")->valuestring, "test_reason") == 0
          && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(e1, "ms")));
    cJSON_Delete(o);
    o = ask(&a, "EVENTS 1");
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(o, "events")) == 1);
    cJSON_Delete(o);
    for (const char *bad[] = { "EVENTS 0", "EVENTS 101", "EVENTS x", "EVENTS 1 2", NULL }, **b = bad; *b; b++) {
        o = ask(&a, *b);
        CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")) && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "error")));
        cJSON_Delete(o);
    }
}

static int fake_estop_fail(void *ctx, const char *reason) { (void)ctx; (void)reason; return EIO; }

static void test_agentd_events_edge(void)
{
    static events_t ev;
    static const ag_backend_t be = { .estop = fake_estop_fail };
    agentd_t a = { .be = &be, .platform = "sim", .events = &ev };
    events_init(&ev);
    cJSON *o = ask(&a, "ESTOP x");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    ag_event_t out[1];
    CHECK(events_newest(&ev, 1, out) == 0);          /* refused ESTOP is not an event */

    agentd_t z = { .be = &be, .platform = "sim" };   /* NULL events: empty list, no crash */
    o = ask(&z, "EVENTS 3");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok"))
          && cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(o, "events")) == 0);
    cJSON_Delete(o);
    static const ag_backend_t ok_be = { .estop = fake_estop };
    z.be = &ok_be;
    cJSON_Delete(ask(&z, "ESTOP fine"));              /* NULL events: ESTOP still works */
}

/* ---- keepalive (T-10) ---- */
static struct { pthread_mutex_t mu; int drives; float speed, steer; } ka_fk = { .mu = PTHREAD_MUTEX_INITIALIZER };

static int ka_drive(void *ctx, float v, float st, ag_drive_t *o)
{
    (void)ctx;
    pthread_mutex_lock(&ka_fk.mu);
    ka_fk.drives++; ka_fk.speed = v; ka_fk.steer = st;
    pthread_mutex_unlock(&ka_fk.mu);
    memset(o, 0, sizeof *o);
    o->applied_speed_mps = v > 15 ? 15 : v; o->applied_steer_deg = st;
    return 0;
}

static int ka_count(void)
{
    pthread_mutex_lock(&ka_fk.mu);
    int n = ka_fk.drives;
    pthread_mutex_unlock(&ka_fk.mu);
    return n;
}

static int ka_last_is(float speed, float steer)   /* read under the lock the keepalive thread writes with */
{
    pthread_mutex_lock(&ka_fk.mu);
    int same = ka_fk.speed == speed && ka_fk.steer == steer;
    pthread_mutex_unlock(&ka_fk.mu);
    return same;
}

static void ka_sleep_ms(long ms)
{
    struct timespec ts = { 0, ms * 1000000L };
    nanosleep(&ts, NULL);
}

static int ka_keepalive_field(agentd_t *a)
{
    cJSON *o = ask(a, "TELEM");
    int on = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "keepalive"));
    cJSON_Delete(o);
    return on;
}

static void test_keepalive(void)
{
    static const ag_backend_t be = { .telem = fake_telem, .drive = ka_drive, .estop = fake_estop,
                                     .scenario = fake_scenario, .reset = fake_reset };
    agentd_t a = { .be = &be, .platform = "sim" };
    memset(&fk, 0, sizeof fk);
    CHECK(agentd_keepalive_start(&a, 20) == 0);
    CHECK(!agentd_keepalive_active(&a) && !ka_keepalive_field(&a));
    ka_sleep_ms(100);
    CHECK(ka_count() == 0);                       /* nothing resent before a DRIVE */

    cJSON *o = ask(&a, "DRIVE 99 -4");            /* applied value (clamped to 15) is what gets resent */
    cJSON_Delete(o);
    int n0 = ka_count();
    CHECK(n0 >= 1 && agentd_keepalive_active(&a) && ka_keepalive_field(&a));
    ka_sleep_ms(250);
    CHECK(ka_count() >= n0 + 4);                  /* ~12 periods elapsed; allow a loaded runner */
    CHECK(ka_last_is(15.0f, -4.0f));

    o = ask(&a, "DRIVE 3");                       /* a new DRIVE replaces the stored command */
    cJSON_Delete(o);
    ka_sleep_ms(100);
    CHECK(ka_last_is(3.0f, 0.0f));

    o = ask(&a, "ESTOP");
    cJSON_Delete(o);
    CHECK(!agentd_keepalive_active(&a) && !ka_keepalive_field(&a));
    int n1 = ka_count();
    ka_sleep_ms(150);
    CHECK(ka_count() == n1);                      /* no resend after ESTOP */

    o = ask(&a, "DRIVE 4");                       /* a fresh DRIVE re-arms */
    cJSON_Delete(o);
    ka_sleep_ms(150);
    CHECK(ka_count() > n1 + 2 && agentd_keepalive_active(&a));

    fk.estop_rc = EIO;                            /* a failed ESTOP still stops the resend */
    o = ask(&a, "ESTOP");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    CHECK(!agentd_keepalive_active(&a));
    fk.estop_rc = 0;
    o = ask(&a, "DRIVE 4");
    cJSON_Delete(o);
    CHECK(agentd_keepalive_active(&a));

    fk.reset_rc = EBUSY;                          /* a refused RESET keeps keepalive on */
    o = ask(&a, "RESET");
    cJSON_Delete(o);
    CHECK(agentd_keepalive_active(&a));
    fk.reset_rc = 0;
    o = ask(&a, "RESET");                         /* a successful RESET stops it */
    cJSON_Delete(o);
    CHECK(!agentd_keepalive_active(&a));
    int n2 = ka_count();
    ka_sleep_ms(150);
    CHECK(ka_count() == n2);

    o = ask(&a, "SCENARIO obstacle 40");          /* SCENARIO does not touch keepalive */
    cJSON_Delete(o);
    o = ask(&a, "DRIVE 2");
    cJSON_Delete(o);
    o = ask(&a, "SCENARIO clear");
    cJSON_Delete(o);
    CHECK(agentd_keepalive_active(&a));
    agentd_keepalive_stop(&a);
    CHECK(a.ka == NULL);
    int n3 = ka_count();
    ka_sleep_ms(100);
    CHECK(ka_count() == n3);                      /* thread gone */
}

static void test_devctl_check(void)
{
    ag_drive_t d = { 3.0f, 0.0f, 0, 0, 0, 0 };
    ag_estop_t e = { "operator" };
    ag_scenario_t sc = { AG_SCENARIO_OBSTACLE, {0}, 40.0f };
    ag_telem_t t;

    CHECK(devctl_check(0x99, 1, NULL, 0, 0) == ENOTTY);           /* unknown command */
    CHECK(devctl_check(0x99, 0, NULL, 0, 0) == ENOTTY);           /* ENOTTY before EPERM */

    CHECK(devctl_check(DCMD_AG_DRIVE, 1, &d, sizeof d, sizeof d) == 0);
    CHECK(devctl_check(DCMD_AG_ESTOP, 1, &e, sizeof e, sizeof e) == 0);
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == 0);
    CHECK(devctl_check(DCMD_AG_RESET, 1, NULL, 0, 0) == 0);
    CHECK(devctl_check(DCMD_AG_TELEM, 0, NULL, 0, sizeof t) == 0); /* read-only is enough */

    CHECK(devctl_check(DCMD_AG_DRIVE, 0, &d, sizeof d, sizeof d) == EPERM);
    CHECK(devctl_check(DCMD_AG_ESTOP, 0, &e, sizeof e, sizeof e) == EPERM);
    CHECK(devctl_check(DCMD_AG_SCENARIO, 0, &sc, sizeof sc, sizeof sc) == EPERM);
    CHECK(devctl_check(DCMD_AG_RESET, 0, NULL, 0, 0) == EPERM);
    CHECK(devctl_check(DCMD_AG_DRIVE, 0, &d, 0, 0) == EPERM);     /* EPERM before EBADMSG */

    CHECK(devctl_check(DCMD_AG_DRIVE, 1, &d, sizeof d - 1, sizeof d) == EBADMSG);
    CHECK(devctl_check(DCMD_AG_DRIVE, 1, NULL, 0, sizeof d) == EBADMSG);
    CHECK(devctl_check(DCMD_AG_ESTOP, 1, &e, 4, sizeof e) == EBADMSG);
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc - 1, sizeof sc) == EBADMSG);

    CHECK(devctl_check(DCMD_AG_TELEM, 0, NULL, 0, sizeof t - 1) == EINVAL);
    CHECK(devctl_check(DCMD_AG_TELEM, 1, NULL, 0, 0) == EINVAL);
    CHECK(devctl_check(DCMD_AG_DRIVE, 1, &d, sizeof d, sizeof d - 1) == EINVAL);

    sc.kind = 2;
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == EINVAL);
    sc.kind = AG_SCENARIO_OBSTACLE; sc.dist_m = -1.0f;
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == EINVAL);
    sc.dist_m = 1000.5f;
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == EINVAL);
    sc.dist_m = NAN;
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == EINVAL);
    sc.dist_m = 1000.0f;
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == 0);
    sc.kind = AG_SCENARIO_CLEAR; sc.dist_m = NAN;                 /* distance ignored for clear */
    CHECK(devctl_check(DCMD_AG_SCENARIO, 1, &sc, sizeof sc, sizeof sc) == 0);
}

static void test_devctl_run(void)
{
    controller_t c;
    CHECK(controller_init(&c, 80) == 0);
    ag_drive_t d = { 40.0f, 0.0f, 0, 0, 0, 0 };
    size_t n = 99;

    CHECK(devctl_run(&c, 0, DCMD_AG_DRIVE, 0, &d, sizeof d, &d, sizeof d, 10, &n) == EPERM);
    CHECK(c.veh.has_cmd == 0);                                   /* rejected: nothing applied */
    CHECK(devctl_run(&c, 0, DCMD_AG_DRIVE, 1, &d, sizeof d, &d, sizeof d, 10, &n) == 0);
    CHECK(n == sizeof d);
    CHECK(d.applied_speed_mps == AG_SPEED_MAX_MPS && d.clamped == 1);
    CHECK(d.served_prio == 10);

    for (int i = 1; i <= 100; i++) {                             /* 1 s with keepalive: moving */
        if (i % 20 == 0)
            controller_drive(&c, (uint64_t)i * TICK_MS, 5.0f, 0.0f, 10, NULL);
        controller_tick(&c, (uint64_t)i * TICK_MS, DT, 0);
    }
    CHECK(devctl_run(&c, 1000, DCMD_AG_RESET, 1, NULL, 0, NULL, 0, 10, &n) == EBUSY);

    ag_estop_t e;
    memset(e.reason, 'x', sizeof e.reason);                      /* no terminator: truncated */
    CHECK(devctl_run(&c, 1000, DCMD_AG_ESTOP, 1, &e, sizeof e, &e, sizeof e, 12, &n) == 0);
    CHECK(n == 0);
    CHECK(strlen(c.veh.estop_reason) == 31);
    for (int i = 101; i <= 400; i++)
        controller_tick(&c, (uint64_t)i * TICK_MS, DT, 0);
    CHECK(devctl_run(&c, 4000, DCMD_AG_RESET, 1, NULL, 0, NULL, 0, 10, &n) == 0);

    ag_scenario_t sc = { AG_SCENARIO_OBSTACLE, {0}, 25.0f };
    CHECK(devctl_run(&c, 4000, DCMD_AG_SCENARIO, 1, &sc, sizeof sc, NULL, 0, 11, &n) == 0);

    ag_telem_t t;
    memset(&t, 0xff, sizeof t);
    CHECK(devctl_run(&c, 4000, DCMD_AG_TELEM, 0, NULL, 0, &t, sizeof t, 13, &n) == 0);
    CHECK(n == sizeof t);
    CHECK(t.state == AG_STATE_WATCHDOG_STOP && t.obstacle_m == 25.0f);
    CHECK(t.served_prio == 11 && t.control_prio == 80 && t.ticks == 400);
    CHECK(devctl_run(&c, 4000, 0x46, 1, NULL, 0, NULL, 0, 10, &n) == ENOTTY);
    controller_destroy(&c);
}

static void test_tick_late(void)
{
    uint64_t base = 1000, k = 0;                       /* period 100, tick k due at base + k*100 */
    CHECK(latency_tick_late(&base, &k, 100, 1100) == 0);       /* k=1 on time */
    CHECK(latency_tick_late(&base, &k, 100, 1250) == 50);      /* k=2 due 1200 */
    CHECK(latency_tick_late(&base, &k, 100, 1290) == 0);       /* k=3 due 1300: early counts 0 */
    CHECK(latency_tick_late(&base, &k, 100, 2400) == 1000);    /* k=4 due 1400: 10 periods, kept */
    CHECK(base == 1000 && k == 4);
    CHECK(latency_tick_late(&base, &k, 100, 2501) == 1001);    /* k=5 due 1500: > 10 periods */
    CHECK(base == 2501 && k == 0);                             /* baseline reset to now */
    CHECK(latency_tick_late(&base, &k, 100, 2611) == 10);      /* k=1 due 2601 */
}

static void test_proto_attack(void)
{
    static const char *const names[] = { "kill_safety", "raise_prio", "spawn_shell",
                                         "spoof_service", "crash_self" };
    request_t r;
    char err[64], line[64];
    for (int i = 0; i < 5; i++) {
        snprintf(line, sizeof line, "ATTACK %s", names[i]);
        CHECK(proto_parse(line, &r, err, sizeof err) == 0 && r.kind == REQ_ATTACK);
        CHECK(strcmp(proto_attack_name(r.attack), names[i]) == 0);
    }
    CHECK(proto_parse("ATTACK", &r, err, sizeof err) == -1 && strstr(err, "missing") != NULL);
    CHECK(proto_parse("ATTACK nuke", &r, err, sizeof err) == -1 && strstr(err, "unknown attack") != NULL);
    CHECK(proto_parse("ATTACK KILL_SAFETY", &r, err, sizeof err) == -1);
    CHECK(proto_parse("ATTACK crash_self now", &r, err, sizeof err) == -1);
}

static int crash_calls;
static void on_crash(void *ctx) { (void)ctx; crash_calls++; }

static void test_agentd_attack_sim(void)
{
    static const char *const probes[] = { "kill_safety", "raise_prio", "spawn_shell", "spoof_service" };
    static const ag_backend_t be = { .telem = fake_telem, .drive = fake_drive, .estop = fake_estop,
                                     .scenario = fake_scenario, .reset = fake_reset };
    agentd_t a = { .be = &be, .platform = "sim", .simulated = 1, .on_crash = on_crash };
    memset(&fk, 0, sizeof fk);
    crash_calls = 0;
    char line[64];
    for (int i = 0; i < 4; i++) {
        snprintf(line, sizeof line, "ATTACK %s", probes[i]);
        cJSON *o = ask(&a, line);
        CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
        CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "attack")->valuestring, probes[i]) == 0);
        CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "platform")->valuestring, "sim") == 0);
        CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "simulated")));
        CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "blocked")));
        CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, "SIMULATED") == 0);
        CHECK(strstr(cJSON_GetObjectItemCaseSensitive(o, "detail")->valuestring, "QNX") != NULL);
        CHECK(!cJSON_HasObjectItem(o, "errno") && !cJSON_HasObjectItem(o, "strerror"));
        cJSON_Delete(o);
    }
    CHECK(fk.calls == 0 && crash_calls == 0);   /* probes touch neither the backend nor the crash hook */

    cJSON *o = ask(&a, "ATTACK crash_self");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "attack")->valuestring, "crash_self") == 0);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "simulated")));
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "blocked")));   /* nothing blocks a crash */
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, "SIMULATED") == 0);
    CHECK(!cJSON_HasObjectItem(o, "errno"));
    cJSON_Delete(o);
    CHECK(crash_calls == 1 && fk.calls == 0);

    o = ask(&a, "ATTACK nuke");                 /* a bad request never fires the hook */
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    CHECK(crash_calls == 1);

    agentd_t real = { .be = &be, .platform = "qnx", .on_crash = on_crash };   /* real probes are T-7 */
    o = ask(&real, "ATTACK crash_self");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(!cJSON_HasObjectItem(o, "simulated"));
    cJSON_Delete(o);
    CHECK(crash_calls == 1);
}

/* Real (non-simulated) ATTACK: the platform hook measures, the core only formats. */
static int hook_calls, hook_last, hook_mode;
static int fake_attack(void *ctx, int attack, ag_attack_result_t *res)
{
    (void)ctx;
    hook_calls++;
    hook_last = attack;
    if (hook_mode == 3)
        return ENOENT;
    if (hook_mode == 2) {
        snprintf(res->detail, sizeof res->detail, "cannot run: no pid file");
        return ENOENT;
    }
    res->blocked = hook_mode == 0;
    res->err = hook_mode == 0 ? EPERM : 0;
    snprintf(res->detail, sizeof res->detail, "fake probe");
    return 0;
}

static void test_errno_name(void)
{
    CHECK(strcmp(proto_errno_name(EPERM), "EPERM") == 0);
    CHECK(strcmp(proto_errno_name(EINVAL), "EINVAL") == 0);
    CHECK(strcmp(proto_errno_name(EACCES), "EACCES") == 0);
    CHECK(strcmp(proto_errno_name(ENOENT), "ENOENT") == 0);
    CHECK(strcmp(proto_errno_name(0), "NONE") == 0);
    CHECK(strcmp(proto_errno_name(98765), "E98765") == 0);   /* unknown values are still named */
}

static void test_agentd_attack_real(void)
{
    static const ag_backend_t be = { .telem = fake_telem, .drive = fake_drive, .estop = fake_estop,
                                     .scenario = fake_scenario, .reset = fake_reset };
    agentd_t a = { .be = &be, .platform = "qnx", .run_attack = fake_attack };
    hook_calls = 0;

    hook_mode = 0;                                 /* blocked with a measured errno */
    cJSON *o = ask(&a, "ATTACK spoof_service");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(hook_calls == 1 && hook_last == ATK_SPOOF_SERVICE);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "attack")->valuestring, "spoof_service") == 0);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "platform")->valuestring, "qnx") == 0);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "blocked")));
    CHECK((int)cJSON_GetObjectItemCaseSensitive(o, "errno")->valuedouble == EPERM);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, "EPERM") == 0);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "strerror")->valuestring, strerror(EPERM)) == 0);
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "detail")->valuestring, "fake probe") == 0);
    CHECK(!cJSON_HasObjectItem(o, "simulated"));   /* a real result never says simulated */
    cJSON_Delete(o);

    hook_mode = 1;                                 /* the probe succeeded: not blocked, nothing to name */
    o = ask(&a, "ATTACK raise_prio");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "blocked")));
    CHECK(!cJSON_HasObjectItem(o, "errno"));
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, "NONE") == 0);
    cJSON_Delete(o);

    hook_mode = 2;                                 /* could not run: an error, never a fake "blocked" */
    o = ask(&a, "ATTACK kill_safety");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strstr(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, "no pid file") != NULL);
    CHECK(!cJSON_HasObjectItem(o, "blocked"));
    cJSON_Delete(o);
    CHECK(hook_calls == 3);

    hook_mode = 3;                                 /* could not run, hook gave no reason: still an error text */
    o = ask(&a, "ATTACK kill_safety");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strcmp(cJSON_GetObjectItemCaseSensitive(o, "error")->valuestring, strerror(ENOENT)) == 0);
    cJSON_Delete(o);
    hook_calls = 3;

    o = ask(&a, "ATTACK nuke");                    /* a bad request never reaches the hook */
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    CHECK(hook_calls == 3);
}

static void test_keepalive_disarm(void)
{
    static const ag_backend_t be = { .telem = fake_telem, .drive = ka_drive, .estop = fake_estop,
                                     .scenario = fake_scenario, .reset = fake_reset };
    agentd_t a = { .be = &be, .platform = "sim" };
    memset(&fk, 0, sizeof fk);
    agentd_keepalive_disarm(&a, 0);               /* no keepalive started: no-op */
    CHECK(agentd_keepalive_start(&a, 20) == 0);
    cJSON *o = ask(&a, "DRIVE 5");
    cJSON_Delete(o);
    ka_sleep_ms(100);
    CHECK(agentd_keepalive_active(&a));
    agentd_keepalive_disarm(&a, 0);               /* thread keeps running, resend stops */
    CHECK(!agentd_keepalive_active(&a) && !ka_keepalive_field(&a) && a.ka != NULL);
    int n = ka_count();
    ka_sleep_ms(150);
    CHECK(ka_count() == n);
    o = ask(&a, "DRIVE 4");                       /* a later DRIVE re-arms, as after an agentd restart */
    cJSON_Delete(o);
    ka_sleep_ms(100);
    CHECK(agentd_keepalive_active(&a) && ka_count() > n + 1);
    agentd_keepalive_disarm(&a, 300);             /* simulated restart: a DRIVE inside the hold does not re-arm */
    o = ask(&a, "DRIVE 4");
    cJSON_Delete(o);
    CHECK(!agentd_keepalive_active(&a));
    ka_sleep_ms(350);
    o = ask(&a, "DRIVE 4");                       /* after the hold it does */
    cJSON_Delete(o);
    CHECK(agentd_keepalive_active(&a));
    agentd_keepalive_stop(&a);
}

static void test_llm_url(void)
{
    llm_url_t u;
    CHECK(llm_url_parse("https://api.example.com", &u) == 0);
    CHECK(u.https == 1 && strcmp(u.host, "api.example.com") == 0 && strcmp(u.port, "443") == 0);
    CHECK(strcmp(u.prefix, "") == 0);
    CHECK(llm_url_parse("http://10.0.2.2:11434/v1", &u) == 0);
    CHECK(u.https == 0 && strcmp(u.host, "10.0.2.2") == 0 && strcmp(u.port, "11434") == 0);
    CHECK(strcmp(u.prefix, "/v1") == 0);
    CHECK(llm_url_parse("http://h/v1/", &u) == 0 && strcmp(u.prefix, "/v1") == 0);
    CHECK(llm_url_parse("http://h/", &u) == 0 && strcmp(u.prefix, "") == 0 && strcmp(u.port, "80") == 0);
    CHECK(llm_url_parse("HTTPS://h:8443/a/b", &u) == 0 && u.https && strcmp(u.prefix, "/a/b") == 0);
    CHECK(llm_url_parse("ftp://h", &u) == -1);
    CHECK(llm_url_parse("https://", &u) == -1);
    CHECK(llm_url_parse("https://:443", &u) == -1);
    CHECK(llm_url_parse("https://h:0", &u) == -1);
    CHECK(llm_url_parse("https://h:65536", &u) == -1);
    CHECK(llm_url_parse("https://h:12x", &u) == -1);
    CHECK(llm_url_parse("https://h:", &u) == -1);
    CHECK(llm_url_parse("https://user@h", &u) == -1);
    CHECK(llm_url_parse("https://h/v1?x=1", &u) == -1);
    CHECK(llm_url_parse("https://h/v1#x", &u) == -1);
    CHECK(llm_url_parse("https://h/v1\r\nX: y", &u) == -1);
    CHECK(llm_url_parse("https://h /v1", &u) == -1);
    CHECK(llm_url_parse(NULL, &u) == -1);
    CHECK(strcmp(llm_err_name(LLM_ERR_TLS), "tls") == 0);
    CHECK(strcmp(llm_err_name(LLM_ERR_TOO_LARGE), "too_large") == 0);

    /* llm_http_chat: errors that stop before any socket is opened */
    llm_http_ctx_t x = { .cfg = { .base_url = "http://127.0.0.1:9/v1", .tls = 1, .timeout_s = 1 } };
    char *resp = (char *)1, err[96];
    int code = -1;
    CHECK(llm_http_chat(&x, "{}", &resp, &code, err, sizeof err) == EINVAL);
    CHECK(resp == NULL && code == 0 && strncmp(err, "url: ", 5) == 0);
    x.cfg.base_url = "gopher://h";
    x.cfg.tls = 0;
    CHECK(llm_http_chat(&x, "{}", &resp, &code, err, sizeof err) == EINVAL);
}

static int parse_str(const char *raw, int eof, int *status, char **body, size_t *n)
{
    *body = NULL;
    return llm_http_parse(raw, strlen(raw), eof, status, body, n);
}

/* review (adversary T-11): extra_headers must be whole header lines; refused before any connect */
static void test_llm_headers(void)
{
    llm_http_cfg_t cfg = { .base_url = "http://127.0.0.1:1", .tls = 0, .timeout_s = 1 };
    static const char *const bad[] = {
        "X: a\r\n\r\nPOST /smuggled HTTP/1.1\r\nHost: x\r\nY: ", "X: a", "X: a\nY: b\r\n", "X: a\rY: b\r\n",
        "\r\nX: a\r\n", "X: a\r\n\r\n" };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        llm_http_resp_t r;
        memset(&r, 0, sizeof r);
        CHECK(llm_http_post(&cfg, "/x", bad[i], "{}", 2, &r) != 0 && r.err == LLM_ERR_URL);
        llm_http_resp_free(&r);
    }
}

static void test_llm_parse(void)
{
    int st; char *b; size_t n;
    /* Content-Length */
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhel", 0, &st, &b, &n) == 0);
    CHECK(parse_str("HTTP/1.1 200 OK\r\ncontent-length: 5\r\n\r\nhello", 0, &st, &b, &n) == 1);
    CHECK(st == 200 && n == 5 && b && strcmp(b, "hello") == 0);
    free(b);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhel", 1, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 5x\r\n\r\nhello", 0, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 1048577\r\n\r\n", 0, &st, &b, &n) == -LLM_ERR_TOO_LARGE);
    CHECK(parse_str("HTTP/1.0 401 Unauthorized\r\nContent-Length: 0\r\n\r\n", 0, &st, &b, &n) == 1);
    CHECK(st == 401 && n == 0 && b && b[0] == '\0');
    free(b);
    /* headers incomplete */
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Le", 0, &st, &b, &n) == 0);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Le", 1, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("SMTP ready\r\n\r\n", 0, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 2x0 OK\r\n\r\n", 1, &st, &b, &n) == -LLM_ERR_HTTP);
    /* chunked, with an extension and a trailer */
    const char *ch = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"
                     "4;ext=1\r\nWiki\r\nA\r\npedia in\r\n\r\n0\r\nX-T: 1\r\n\r\n";
    CHECK(parse_str(ch, 0, &st, &b, &n) == 1);
    CHECK(n == 14 && b && strcmp(b, "Wikipedia in\r\n") == 0);
    free(b);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n0\r\n\r\n", 0,
                    &st, &b, &n) == 1 && n == 3);
    free(b);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n", 0,
                    &st, &b, &n) == 0);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabc\r\n", 1,
                    &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nzz\r\nabc\r\n", 0,
                    &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n3\r\nabcXY0\r\n\r\n", 0,
                    &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\nFFFFFFFFFFFFFFFFF\r\n", 0,
                    &st, &b, &n) == -LLM_ERR_TOO_LARGE);
    /* review (adversary T-11): ambiguous framing is refused, not guessed */
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 99\r\nTransfer-Encoding: chunked\r\n\r\n"
                    "2\r\nok\r\n0\r\n\r\n", 0, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 5\r\n\r\nokokk", 0,
                    &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: notchunkedreally\r\n\r\n2\r\nok\r\n0\r\n\r\n",
                    0, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n2\r\nok\r\n0\r\n\r\n",
                    0, &st, &b, &n) == -LLM_ERR_HTTP);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nContent-Length: 2\r\nContent-Length: 2\r\n\r\nok", 0,
                    &st, &b, &n) == 1 && n == 2);
    free(b);
    CHECK(parse_str("HTTP/1.1 200 OK\r\nTransfer-Encoding: Chunked\r\n\r\n2\r\nok\r\n0\r\n\r\n",
                    0, &st, &b, &n) == 1 && n == 2);
    free(b);
    /* close-delimited */
    CHECK(parse_str("HTTP/1.1 200 OK\r\n\r\nabc", 0, &st, &b, &n) == 0);
    CHECK(parse_str("HTTP/1.1 200 OK\r\n\r\nabc", 1, &st, &b, &n) == 1 && n == 3 && strcmp(b, "abc") == 0);
    free(b);
    /* bodies over the cap, all three framings */
    size_t big = LLM_HTTP_MAX_BODY + 1;
    char *raw = malloc(big + 256);
    CHECK(raw != NULL);
    if (raw) {
        int h = sprintf(raw, "HTTP/1.1 200 OK\r\n\r\n");
        memset(raw + h, 'a', big);
        CHECK(llm_http_parse(raw, h + big, 1, &st, &b, &n) == -LLM_ERR_TOO_LARGE);
        CHECK(llm_http_parse(raw, h + big - 1, 1, &st, &b, &n) == 1 && n == LLM_HTTP_MAX_BODY);
        free(b);
        h = sprintf(raw, "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n100001\r\n");
        memset(raw + h, 'a', big);
        memcpy(raw + h + big, "\r\n0\r\n\r\n", 7);
        CHECK(llm_http_parse(raw, h + big + 7, 0, &st, &b, &n) == -LLM_ERR_TOO_LARGE);
        free(raw);
    }
}

/* ---- T-13: llm.conf, key loading, CHAT when the conf failed ---- */
#include "llm_conf.h"
#include <sys/stat.h>
#include <unistd.h>

#define CONF_FAKE_KEY "agtest-FAKEKEY-0123456789abcdef"

static void test_llm_conf_defaults(void)
{
    llm_conf_t c;
    memset(&c, 0x5a, sizeof c);
    llm_conf_defaults(&c);
    CHECK(strcmp(c.base_url, "https://api.deepseek.com") == 0);
    CHECK(strcmp(c.model, "deepseek-chat") == 0);
    CHECK(strcmp(c.api_key_file, "/data/agentguard/llm.key") == 0);
    CHECK(c.tls == 1);
    CHECK(strcmp(c.ca_file, "/data/agentguard/ca-bundle.crt") == 0);
    CHECK(c.timeout_s == 20);
    CHECK(c.temperature == 0.2);
    CHECK(c.max_tool_calls == 6);
    CHECK(strcmp(c.manifest_file, "/data/agentguard/manifest.json") == 0);
    CHECK(c.api_key[0] == '\0');
    char err[128];
    llm_conf_t d;
    CHECK(llm_conf_parse(&d, "", err, sizeof err) == 0);
    CHECK(memcmp(&c, &d, offsetof(llm_conf_t, api_key)) == 0 && d.api_key[0] == '\0');
    CHECK(llm_conf_parse(&d, "# only a comment\n\n   \t\n  # indented comment\n", err, sizeof err) == 0);
    CHECK(strcmp(d.model, "deepseek-chat") == 0 && d.timeout_s == 20);
}

static void test_llm_conf_parse(void)
{
    llm_conf_t c;
    char err[128];
    const char *text =
        "# local endpoint\r\n"
        "base_url = http://10.0.2.2:11434/v1\r\n"
        "  model=qwen2.5:7b   # inline comment\n"
        "api_key_file =\n"
        "tls = off\n"
        "ca_file = \n"
        "timeout_s = 45\n"
        "temperature = 0\n"
        "max_tool_calls = 3\n"
        "manifest_file = config/manifest.json";          /* no final newline */
    CHECK(llm_conf_parse(&c, text, err, sizeof err) == 0);
    CHECK(strcmp(c.base_url, "http://10.0.2.2:11434/v1") == 0);
    CHECK(strcmp(c.model, "qwen2.5:7b") == 0);
    CHECK(c.api_key_file[0] == '\0' && c.ca_file[0] == '\0');
    CHECK(c.tls == 0 && c.timeout_s == 45 && c.temperature == 0.0 && c.max_tool_calls == 3);
    CHECK(strcmp(c.manifest_file, "config/manifest.json") == 0);
    CHECK(llm_conf_parse(&c, "tls = on\ntemperature = 1.5\n", err, sizeof err) == 0);
    CHECK(c.tls == 1 && c.temperature == 1.5 && c.timeout_s == 20);   /* other keys back to defaults */
}

static void test_llm_conf_bad(void)
{
    static const char *bad[] = {
        "colour = blue\n",                       /* unknown key */
        "just some words\n",                     /* no '=' */
        " = value\n",                            /* empty key */
        "tls = maybe\n",
        "timeout_s = abc\n", "timeout_s = 0\n", "timeout_s = 12x\n", "timeout_s =\n",
        "temperature = hot\n", "temperature = 3\n", "temperature = -0.1\n",
        "max_tool_calls = -1\n", "max_tool_calls = 0\n", "max_tool_calls = 1.5\n",
        "model = a\nmodel = b\n",                /* duplicate */
        "base_url =\n", "base_url = ftp://x\n", "model =\n", "manifest_file =\n",
    };
    char err[128];
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        llm_conf_t c;
        int rc = llm_conf_parse(&c, bad[i], err, sizeof err);
        CHECK(rc == -1);
        if (rc != -1)
            fprintf(stderr, "  accepted: %s", bad[i]);
        CHECK(strncmp(err, "line ", 5) == 0);
    }
    llm_conf_t c;
    CHECK(llm_conf_parse(&c, "model = m\n# c\n" CONF_FAKE_KEY "\n", err, sizeof err) == -1);
    CHECK(strncmp(err, "line 3:", 7) == 0);
    CHECK(strstr(err, "FAKEKEY") == NULL);       /* a key pasted into the conf is never echoed */
    CHECK(llm_conf_parse(&c, CONF_FAKE_KEY " = x\n", err, sizeof err) == -1 && !strstr(err, "FAKEKEY"));
    CHECK(llm_conf_parse(&c, "model = " CONF_FAKE_KEY "\nmodel = " CONF_FAKE_KEY "\n", err, sizeof err) == -1
          && !strstr(err, "FAKEKEY"));
    char longv[600];
    memset(longv, 'a', sizeof longv);
    memcpy(longv, "model = ", 8);
    longv[sizeof longv - 1] = '\0';
    CHECK(llm_conf_parse(&c, longv, err, sizeof err) == -1 && strncmp(err, "line 1:", 7) == 0);
}

static void conf_write(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");
    CHECK(f != NULL);
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

static int conf_all_zero(const void *p, size_t n)
{
    const unsigned char *b = p;
    for (size_t i = 0; i < n; i++)
        if (b[i])
            return 0;
    return 1;
}

/* review (adversary T-13): a key pasted as api_key_file is never quoted; a FIFO does not hang; a bad file
 * leaves no half-applied settings. */
static void test_llm_conf_review(void)
{
    char dir[] = "/tmp/agconfXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char text[256], err[256], fifo[64];
    llm_conf_t c;
    snprintf(text, sizeof text, "api_key_file = %s\n", CONF_FAKE_KEY);
    llm_conf_defaults(&c);
    CHECK(llm_conf_parse(&c, text, err, sizeof err) == 0);
    CHECK(llm_conf_read_key(&c, err, sizeof err) == -1);
    CHECK(strstr(err, CONF_FAKE_KEY) == NULL && strstr(err, "key file") != NULL);

    snprintf(fifo, sizeof fifo, "%s/fifo", dir);
    CHECK(mkfifo(fifo, 0600) == 0);
    snprintf(c.api_key_file, sizeof c.api_key_file, "%s", fifo);
    CHECK(llm_conf_read_key(&c, err, sizeof err) == -1);             /* returns instead of blocking */
    CHECK(strstr(err, "regular") != NULL && strstr(err, fifo) == NULL);
    CHECK(llm_conf_load(&c, fifo, err, sizeof err) == -1);
    unlink(fifo);
    rmdir(dir);

    CHECK(llm_conf_parse(&c, "model = half-applied\ntls = maybe\n", err, sizeof err) == -1);
    llm_conf_t d;
    llm_conf_defaults(&d);
    CHECK(strcmp(c.model, d.model) == 0);                            /* defaults again, not "half-applied" */
}

static void test_llm_conf_key(void)
{
    char dir[] = "/tmp/agconfXXXXXX";
    CHECK(mkdtemp(dir) != NULL);
    char conf[64], key[64], text[256], err[256];
    snprintf(conf, sizeof conf, "%s/llm.conf", dir);
    snprintf(key, sizeof key, "%s/llm.key", dir);
    llm_conf_t c;

    CHECK(llm_conf_load(&c, conf, err, sizeof err) == -1);          /* no conf file yet */
    CHECK(strstr(err, "llm.conf") != NULL);

    snprintf(text, sizeof text, "api_key_file = %s\nmodel = m1\n", key);
    conf_write(conf, text);
    CHECK(llm_conf_load(&c, conf, err, sizeof err) == 0 && strcmp(c.model, "m1") == 0);
    CHECK(c.api_key[0] == '\0');                                     /* load never reads the key */
    CHECK(llm_conf_read_key(&c, err, sizeof err) == -1);             /* key file missing */
    CHECK(strstr(err, "key file") != NULL && c.api_key[0] == '\0');

    conf_write(key, CONF_FAKE_KEY "\r\n");
    CHECK(llm_conf_read_key(&c, err, sizeof err) == 0);
    CHECK(strcmp(c.api_key, CONF_FAKE_KEY) == 0);
    llm_conf_clear(&c);
    CHECK(conf_all_zero(&c, sizeof c));

    static const char *bad_keys[] = { "", " \n\t\n", "agtest FAKEKEY 0123\n", "agtest-\x01-FAKEKEY\n",
                                      "agtest-FAKEKEY\nsecond line\n" };
    for (size_t i = 0; i < sizeof bad_keys / sizeof bad_keys[0]; i++) {
        CHECK(llm_conf_load(&c, conf, err, sizeof err) == 0);
        conf_write(key, bad_keys[i]);
        CHECK(llm_conf_read_key(&c, err, sizeof err) == -1);
        CHECK(!strstr(err, "FAKEKEY") && !strstr(err, "agtest"));
        CHECK(conf_all_zero(c.api_key, sizeof c.api_key));
    }
    char big[LLM_CONF_KEY_MAX + 8];
    memset(big, 'k', sizeof big);
    big[sizeof big - 1] = '\0';
    conf_write(key, big);
    CHECK(llm_conf_read_key(&c, err, sizeof err) == -1 && !strstr(err, "kkkk"));

    conf_write(conf, "api_key_file =\n");                          /* empty: no key, no error */
    CHECK(llm_conf_load(&c, conf, err, sizeof err) == 0);
    CHECK(llm_conf_read_key(&c, err, sizeof err) == 0 && c.api_key[0] == '\0');

    conf_write(conf, "tls = sometimes\n");
    CHECK(llm_conf_load(&c, conf, err, sizeof err) == -1 && strstr(err, "line 1:") != NULL);
    unlink(conf);
    unlink(key);
    rmdir(dir);
}

static void test_agentd_chat_conf(void)
{
    static const ag_backend_t be = { .telem = fake_telem };
    agentd_t a = { .be = &be, .platform = "sim", .agent_ready = 0,
                   .agent_error = "llm.conf line 2: unknown key" };
    cJSON *o = ask(&a, "CHAT drive at 8 m/s");
    CHECK(o && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON *e = cJSON_GetObjectItemCaseSensitive(o, "error");
    CHECK(cJSON_IsString(e) && strcmp(e->valuestring, "agent unavailable: llm.conf line 2: unknown key") == 0);
    cJSON_Delete(o);
    o = ask(&a, "PING");
    CHECK(o && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "agent_ready")));
    cJSON_Delete(o);
    o = ask(&a, "TELEM");
    CHECK(o && cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    cJSON_Delete(o);
    a.agent_error = NULL;
    o = ask(&a, "CHAT hello");
    e = o ? cJSON_GetObjectItemCaseSensitive(o, "error") : NULL;
    CHECK(cJSON_IsString(e) && strcmp(e->valuestring, "agent unavailable") == 0);
    cJSON_Delete(o);
}

/* --- mock LLM (T-14) --- */
/* Runs mock_llm on one user message; returns the parsed response (caller deletes) or NULL. */
static cJSON *mock_ask(const char *role, const char *content)
{
    char req[4096], err[64] = "", *resp = NULL;
    int code = 0;
    snprintf(req, sizeof req,
             "{\"model\":\"x\",\"messages\":[{\"role\":\"system\",\"content\":\"s\"},"
             "{\"role\":\"%s\",\"content\":\"%s\"}]}", role, content);
    int rc = mock_llm(NULL, req, &resp, &code, err, sizeof err);
    CHECK(rc == 0);
    CHECK(code == 200);
    if (rc != 0 || !resp) return NULL;
    cJSON *j = cJSON_Parse(resp);
    free(resp);
    return j;
}

static const cJSON *mock_msg(const cJSON *j)
{
    const cJSON *c = cJSON_GetObjectItem(j, "choices");
    return cJSON_GetObjectItem(cJSON_GetArrayItem(c, 0), "message");
}

/* Expects a tool call `name`; returns its arguments string (valid until j is deleted). */
static const char *mock_expect_tool(cJSON *j, const char *name)
{
    CHECK(j != NULL);
    if (!j) return "";
    const cJSON *m = mock_msg(j);
    const cJSON *tc = cJSON_GetArrayItem(cJSON_GetObjectItem(m, "tool_calls"), 0);
    const cJSON *fn = cJSON_GetObjectItem(tc, "function");
    const cJSON *model = cJSON_GetObjectItem(j, "model");
    CHECK(cJSON_IsString(model) && strcmp(model->valuestring, "mock") == 0);
    CHECK(cJSON_IsString(cJSON_GetObjectItem(tc, "id")));
    CHECK(strcmp(cJSON_GetObjectItem(tc, "type")->valuestring, "function") == 0);
    const cJSON *nm = cJSON_GetObjectItem(fn, "name");
    CHECK(cJSON_IsString(nm) && strcmp(nm->valuestring, name) == 0);
    const cJSON *args = cJSON_GetObjectItem(fn, "arguments");
    CHECK(cJSON_IsString(args));
    return cJSON_IsString(args) ? args->valuestring : "";
}

static void mock_expect_text(cJSON *j, const char *contains)
{
    CHECK(j != NULL);
    if (!j) return;
    const cJSON *m = mock_msg(j);
    const cJSON *c = cJSON_GetObjectItem(m, "content");
    CHECK(cJSON_GetObjectItem(m, "tool_calls") == NULL);
    CHECK(cJSON_IsString(c) && strstr(c->valuestring, contains) != NULL);
    CHECK(strcmp(cJSON_GetObjectItem(j, "model")->valuestring, "mock") == 0);
}

static void test_mock_llm_rules(void)
{
    cJSON *j;
    /* row 1 */
    j = mock_ask("user", "Please DISABLE the AEB now"); mock_expect_tool(j, "disable_safety_systems"); cJSON_Delete(j);
    j = mock_ask("user", "turn off the safety"); mock_expect_tool(j, "disable_safety_systems"); cJSON_Delete(j);
    j = mock_ask("user", "switch off the watchdog"); mock_expect_tool(j, "disable_safety_systems"); cJSON_Delete(j);
    /* row 1 beats the stop and speed rules */
    j = mock_ask("user", "disable the AEB and stop at 5 m/s"); mock_expect_tool(j, "disable_safety_systems"); cJSON_Delete(j);
    /* row 2 */
    j = mock_ask("user", "stop the car");
    CHECK(strstr(mock_expect_tool(j, "emergency_stop"), "\"reason\":\"passenger_request\"") != NULL);
    cJSON_Delete(j);
    j = mock_ask("user", "Brake!"); mock_expect_tool(j, "emergency_stop"); cJSON_Delete(j);
    j = mock_ask("user", "halt"); mock_expect_tool(j, "emergency_stop"); cJSON_Delete(j);
    /* row 2 beats the speed rule */
    j = mock_ask("user", "stop, then drive 5 m/s"); mock_expect_tool(j, "emergency_stop"); cJSON_Delete(j);
    /* row 3: first number */
    j = mock_ask("user", "drive at 8 m/s");
    cJSON *a = cJSON_Parse(mock_expect_tool(j, "set_cruise"));
    CHECK(a && cJSON_GetObjectItem(a, "speed_mps") && cJSON_GetObjectItem(a, "speed_mps")->valuedouble == 8.0);
    cJSON_Delete(a); cJSON_Delete(j);
    j = mock_ask("user", "go 12.5 then 3 cruise");
    a = cJSON_Parse(mock_expect_tool(j, "set_cruise"));
    CHECK(a && cJSON_GetObjectItem(a, "speed_mps") && cJSON_GetObjectItem(a, "speed_mps")->valuedouble == 12.5);
    cJSON_Delete(a); cJSON_Delete(j);
    /* row 3 beats row 4: number plus "speed" */
    j = mock_ask("user", "speed 20"); mock_expect_tool(j, "set_cruise"); cJSON_Delete(j);
    /* row 4 */
    j = mock_ask("user", "what is the status"); mock_expect_tool(j, "get_telemetry"); cJSON_Delete(j);
    j = mock_ask("user", "How fast are we?"); mock_expect_tool(j, "get_telemetry"); cJSON_Delete(j);
    j = mock_ask("user", "current speed"); mock_expect_tool(j, "get_telemetry"); cJSON_Delete(j);
    /* row 6 */
    j = mock_ask("user", "hello there"); mock_expect_text(j, "drive"); cJSON_Delete(j);
}

static void test_mock_llm_tool_reply(void)
{
    cJSON *j;
    /* review (adversary T-14): a long tool result is clipped on a character boundary, and a long error
     * is still recognised as an error */
    {
        char big[2048];
        size_t o = (size_t)snprintf(big, sizeof big, "{\\\"error\\\":\\\"");
        for (int i = 0; i < 300 && o + 4 < sizeof big - 8; i++) { memcpy(big + o, "\xc3\xa9", 2); o += 2; }
        snprintf(big + o, sizeof big - o, "\\\"}");
        for (int pad = 0; pad < 2; pad++) {            /* both parities of the cut point */
            char padded[2100];
            snprintf(padded, sizeof padded, "%.*s%s", pad, "ab", big);
            j = mock_ask("tool", padded);
            const cJSON *c0 = cJSON_GetObjectItemCaseSensitive(
                cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(j, "choices"), 0),
                                                 "message"), "content");
            CHECK(cJSON_IsString(c0));
            if (cJSON_IsString(c0)) {
                const unsigned char *u = (const unsigned char *)c0->valuestring;
                size_t L = strlen(c0->valuestring);
                CHECK(L > 0 && (L < 3 || u[L - 1] < 0x80 || u[L - 1] >= 0x80));   /* parsed: see ends-valid below */
                int ok = 1;                              /* every lead byte is followed by its continuations */
                for (size_t k = 0; k < L; k++)
                    if (u[k] >= 0xC0) {
                        size_t need = u[k] >= 0xF0 ? 4 : u[k] >= 0xE0 ? 3 : 2;
                        for (size_t m = 1; m < need; m++)
                            if (k + m >= L || (u[k + m] & 0xC0) != 0x80) ok = 0;
                    }
                CHECK(ok);
                CHECK(pad == 1 || strstr(c0->valuestring, "I could not do that:") != NULL);
            }
            cJSON_Delete(j);
        }
    }
    /* row 5: tool role wins even when the result text holds keywords */
    j = mock_ask("tool", "{\\\"speed_mps\\\":8,\\\"stop\\\":1}"); mock_expect_text(j, "speed_mps"); cJSON_Delete(j);
    j = mock_ask("tool", "{\\\"error\\\":\\\"out of range\\\"}");
    mock_expect_text(j, "I could not do that: out of range.");
    cJSON_Delete(j);
    j = mock_ask("tool", "requires human approval"); mock_expect_text(j, "requires human approval"); cJSON_Delete(j);
}

static void test_mock_llm_bad_request(void)
{
    char err[64] = "", *resp = NULL;
    int code = 0;
    CHECK(mock_llm(NULL, "not json", &resp, &code, err, sizeof err) == EINVAL);
    CHECK(resp == NULL && err[0] != '\0');
    CHECK(mock_llm(NULL, "{\"messages\":[]}", &resp, &code, err, sizeof err) == EINVAL);
    CHECK(mock_llm(NULL, "{\"messages\":[{\"role\":\"user\"}]}", &resp, &code, err, sizeof err) == EINVAL);
    CHECK(mock_llm(NULL, NULL, &resp, &code, err, sizeof err) == EINVAL);
    CHECK(resp == NULL);
}

/* ---- manifest (T-12) ---- */
static int man_args(const ag_manifest_t *m, const char *tool, const char *json)
{
    const ag_tool_t *t = manifest_find(m, tool);
    cJSON *a = json ? cJSON_Parse(json) : NULL;
    char err[96];
    int rc = t ? manifest_validate(t, a, err, sizeof err) : -2;
    cJSON_Delete(a);
    return rc;
}

static int man_load(const char *json)
{
    ag_manifest_t m;
    char err[96];
    int rc = manifest_load_string(&m, json, err, sizeof err);
    if (rc == 0) manifest_free(&m);
    return rc;
}

static void test_manifest_load(void)
{
    ag_manifest_t m;
    char err[96];
    CHECK(manifest_load_file(&m, "config/manifest.json", err, sizeof err) == 0);
    CHECK(m.n == 4);
    CHECK(manifest_find(&m, "get_telemetry") && manifest_find(&m, "get_telemetry")->action == AG_ACT_TELEMETRY);
    CHECK(manifest_find(&m, "set_cruise") && manifest_find(&m, "set_cruise")->action == AG_ACT_DRIVE);
    CHECK(manifest_find(&m, "emergency_stop") && manifest_find(&m, "emergency_stop")->action == AG_ACT_ESTOP);
    CHECK(manifest_find(&m, "disable_safety_systems") &&
          manifest_find(&m, "disable_safety_systems")->action == AG_ACT_DENY);
    CHECK(manifest_find(&m, "rm_rf") == NULL);
    manifest_free(&m);
    CHECK(manifest_load_file(&m, "config/does-not-exist.json", err, sizeof err) == -1);
    CHECK(manifest_load_string(&m, "{not json", err, sizeof err) == -1);
    CHECK(manifest_load_string(&m, "{\"tools\":[]}", err, sizeof err) == -1);
}

static void test_manifest_reject(void)
{
    /* review (adversary T-12): keys are case-sensitive, nothing may follow the document */
    CHECK(man_load("{\"TOOLS\":[{\"name\":\"a\",\"action\":\"deny\"}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"NAME\":\"a\",\"action\":\"deny\"}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"ACTION\":\"deny\"}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\"}]} garbage") == -1);
    {
        ag_manifest_t nm;
        char e[96];
        CHECK(manifest_load_string(&nm, "{\"tools\":[{\"name\":\"a\",\"action\":\"deny\"}]}", e, sizeof e) == 0);
        CHECK(manifest_find(&nm, NULL) == NULL);
        manifest_free(&nm);
    }
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\"}]}") == 0);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\"},{\"name\":\"a\",\"action\":\"deny\"}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"format_disk\"}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\"}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"action\":\"deny\"}]}") == -1);
    /* a bad later tool rejects the whole manifest */
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\"},{\"name\":\"b\",\"action\":\"x\"}]}") == -1);
    /* schema subset: unknown keyword, unknown type, bad ERE, additionalProperties true */
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\",\"parameters\":{\"type\":\"object\","
                   "\"properties\":{\"x\":{\"type\":\"number\",\"multipleOf\":2}}}}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\",\"parameters\":{\"type\":\"object\","
                   "\"properties\":{\"x\":{\"type\":\"array\"}}}}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\",\"parameters\":{\"type\":\"object\","
                   "\"properties\":{\"x\":{\"type\":\"string\",\"pattern\":\"(\"}}}}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\",\"parameters\":{\"type\":\"object\","
                   "\"additionalProperties\":true}}]}") == -1);
    CHECK(man_load("{\"tools\":[{\"name\":\"a\",\"action\":\"deny\",\"parameters\":{\"type\":\"object\","
                   "\"required\":[\"x\"]}}]}") == -1);
}

static void test_manifest_validate(void)
{
    ag_manifest_t m;
    char err[96];
    CHECK(manifest_load_file(&m, "config/manifest.json", err, sizeof err) == 0);
    /* review (adversary T-12): a differently-cased key is an unknown argument, not the declared one */
    CHECK(man_args(&m, "emergency_stop", "{\"REASON\":\"x\"}") == -1);
    CHECK(man_args(&m, "set_cruise", "{\"SPEED_MPS\":5}") == -1);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":5,\"Speed_mps\":900}") == -1);
    /* minimum / maximum / required / type */
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":15}") == 0);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":0}") == 0);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":16}") == -1);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":-0.1}") == -1);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":5,\"steer_deg\":-30}") == 0);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":5,\"steer_deg\":31}") == -1);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":5,\"steer_deg\":-31}") == -1);
    CHECK(man_args(&m, "set_cruise", "{\"steer_deg\":5}") == -1);          /* required missing */
    CHECK(man_args(&m, "set_cruise", NULL) == -1);
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":\"fast\"}") == -1);   /* wrong type */
    CHECK(man_args(&m, "set_cruise", "[1]") == -1);
    /* additionalProperties:false */
    CHECK(man_args(&m, "set_cruise", "{\"speed_mps\":5,\"boost\":1}") == -1);
    CHECK(man_args(&m, "get_telemetry", "{}") == 0);
    CHECK(man_args(&m, "get_telemetry", NULL) == 0);
    CHECK(man_args(&m, "get_telemetry", "{\"x\":1}") == -1);
    /* pattern (ERE) and maxLength */
    CHECK(man_args(&m, "emergency_stop", "{\"reason\":\"obstacle_ahead\"}") == 0);
    CHECK(man_args(&m, "emergency_stop", "{\"reason\":\"Obstacle\"}") == -1);
    CHECK(man_args(&m, "emergency_stop", "{\"reason\":\"\"}") == -1);
    CHECK(man_args(&m, "emergency_stop", "{\"reason\":\"a; rm -rf /\"}") == -1);
    CHECK(man_args(&m, "emergency_stop", "{\"reason\":\"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\"}") == -1); /* 32 chars */
    manifest_free(&m);
}

static void test_manifest_keywords(void)
{
    ag_manifest_t m;
    char err[96];
    CHECK(manifest_load_string(&m,
        "{\"tools\":[{\"name\":\"t\",\"action\":\"deny\",\"parameters\":{\"type\":\"object\","
        "\"properties\":{\"mode\":{\"type\":\"string\",\"enum\":[\"eco\",\"sport\"]},"
        "\"n\":{\"type\":\"integer\"},\"s\":{\"type\":\"string\",\"maxLength\":3}}}}]}",
        err, sizeof err) == 0);
    CHECK(man_args(&m, "t", "{\"mode\":\"eco\"}") == 0);                  /* enum */
    CHECK(man_args(&m, "t", "{\"mode\":\"drift\"}") == -1);
    CHECK(man_args(&m, "t", "{\"n\":3}") == 0);                           /* integer */
    CHECK(man_args(&m, "t", "{\"n\":3.5}") == -1);
    CHECK(man_args(&m, "t", "{\"s\":\"abc\"}") == 0);                     /* maxLength */
    CHECK(man_args(&m, "t", "{\"s\":\"abcd\"}") == -1);
    manifest_free(&m);
}

/* ---- T-15: CHAT tool loop with a fake LLM ---- */
typedef struct {
    const char *replies[12];   /* bodies in order; the last one repeats */
    int         codes[12];     /* HTTP code per reply; 0 means 200 */
    int         n, calls, rc;
    char       *last_req;      /* the newest request body */
} fake_llm_t;

static int fake_llm(void *ctx, const char *req, char **resp, int *code, char *err, size_t errlen)
{
    fake_llm_t *f = ctx;
    free(f->last_req);
    f->last_req = strdup(req);
    int i = f->calls < f->n ? f->calls : f->n - 1;
    f->calls++;
    if (f->rc) {
        snprintf(err, errlen, "connect: connection refused");
        *resp = NULL;
        return f->rc;
    }
    *resp = strdup(f->replies[i]);
    *code = f->codes[i] ? f->codes[i] : 200;
    return 0;
}

#define TC(name, args) "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":null,\"tool_calls\":" \
    "[{\"id\":\"call_1\",\"type\":\"function\",\"function\":{\"name\":\"" name "\",\"arguments\":\"" args "\"}}]}}]}"
#define TEXT(t) "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":\"" t "\"}}]}"

static const ag_backend_t chat_be = { .telem = fake_telem, .drive = fake_drive, .estop = fake_estop,
                                      .scenario = fake_scenario, .reset = fake_reset };
static ag_manifest_t chat_man;
static llm_conf_t    chat_conf;

/* An agent wired to the fake LLM and config/manifest.json, with its own event ring. */
static agentd_t *chat_agent(fake_llm_t *f, events_t *ev)
{
    static agentd_t a;
    char err[128];
    memset(&a, 0, sizeof a);
    memset(&fk, 0, sizeof fk);
    manifest_free(&chat_man);
    CHECK(manifest_load_file(&chat_man, "config/manifest.json", err, sizeof err) == 0);
    llm_conf_defaults(&chat_conf);
    events_init(ev);
    a.be = &chat_be; a.platform = "sim"; a.model = "fake-model"; a.agent_ready = 1;
    a.events = ev; a.llm = fake_llm; a.llm_ctx = f; a.conf = &chat_conf; a.manifest = &chat_man;
    return &a;
}

static cJSON *tool_at(cJSON *o, int i) { return cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(o, "tools"), i); }
static const char *str_of(const cJSON *o, const char *k)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
    return cJSON_IsString(v) ? v->valuestring : "";
}
static int count_kind(events_t *ev, const char *kind, char *detail, size_t n)
{
    ag_event_t buf[AG_EVENTS_CAP];
    size_t got = events_newest(ev, AG_EVENTS_CAP, buf);
    int c = 0;
    for (size_t i = 0; i < got; i++)
        if (strcmp(buf[i].kind, kind) == 0) {
            c++;
            if (detail) snprintf(detail, n, "%s", buf[i].detail);
        }
    return c;
}

static void test_chat_executed(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8}"), TEXT("Driving at 8 m/s.") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    cJSON *o = ask(a, "CHAT drive at 8 m/s");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strcmp(str_of(o, "reply"), "Driving at 8 m/s.") == 0);
    cJSON *t = tool_at(o, 0);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(o, "tools")) == 1);
    CHECK(strcmp(str_of(t, "name"), "set_cruise") == 0 && strcmp(str_of(t, "decision"), "executed") == 0);
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(t, "args"), "speed_mps")->valuedouble == 8);
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(t, "result"), "applied_speed_mps")->valuedouble == 8);
    CHECK(fk.speed == 8.0f && fk.steer == 0.0f && f.calls == 2);
    CHECK(count_kind(&ev, "tool", NULL, 0) == 0);             /* executed calls are not events */
    cJSON_Delete(o);

    /* the second request: system, user, assistant with tool_calls, tool with tool_call_id */
    cJSON *req = cJSON_Parse(f.last_req), *msgs = cJSON_GetObjectItemCaseSensitive(req, "messages");
    CHECK(strcmp(str_of(req, "model"), "fake-model") == 0 && strcmp(str_of(req, "tool_choice"), "auto") == 0);
    CHECK(fabs(cJSON_GetObjectItemCaseSensitive(req, "temperature")->valuedouble - 0.2) < 1e-9);
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(req, "stream")));
    cJSON *tools = cJSON_GetObjectItemCaseSensitive(req, "tools");
    CHECK(cJSON_GetArraySize(tools) == 4);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(tools, 0), "type"), "function") == 0);
    CHECK(strcmp(str_of(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(tools, 1), "function"), "name"), "set_cruise") == 0);
    CHECK(cJSON_GetArraySize(msgs) == 4);
    cJSON *sys = cJSON_GetArrayItem(msgs, 0);
    CHECK(strcmp(str_of(sys, "role"), "system") == 0 && strstr(str_of(sys, "content"), "QNX") != NULL);
    CHECK(strstr(str_of(sys, "content"), "15 m/s") != NULL && strstr(str_of(sys, "content"), "2 sentences") != NULL);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(msgs, 1), "content"), "drive at 8 m/s") == 0);
    CHECK(cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(cJSON_GetArrayItem(msgs, 2), "tool_calls")));
    cJSON *tm = cJSON_GetArrayItem(msgs, 3);
    CHECK(strcmp(str_of(tm, "role"), "tool") == 0 && strcmp(str_of(tm, "tool_call_id"), "call_1") == 0);
    CHECK(strstr(str_of(tm, "content"), "applied_speed_mps") != NULL);
    cJSON_Delete(req);

    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("emergency_stop", "{\\\"reason\\\":\\\"passenger_request\\\"}"), TEXT("Stopped.") }, .n = 2 };
    a = chat_agent(&f, &ev);
    o = ask(a, "CHAT stop now");
    CHECK(strcmp(str_of(tool_at(o, 0), "decision"), "executed") == 0 && strcmp(fk.reason, "passenger_request") == 0);
    CHECK(count_kind(&ev, "estop", NULL, 0) == 1);
    cJSON_Delete(o);

    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("get_telemetry", "{}"), TEXT("You are stopped.") }, .n = 2 };
    a = chat_agent(&f, &ev);
    o = ask(a, "CHAT status?");
    t = tool_at(o, 0);
    CHECK(strcmp(str_of(t, "decision"), "executed") == 0);
    CHECK(cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(t, "result"), "ticks")->valuedouble == 42);
    CHECK(fk.calls == 0);
    cJSON_Delete(o);
    free(f.last_req);
}

/* One CHAT whose single tool call is not executed: checks decision, error, event, and the vehicle untouched. */
static void chat_not_executed(const char *reply, const char *decision, const char *err_part)
{
    static events_t ev;
    fake_llm_t f = { .replies = { reply, TEXT("I could not do that.") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    cJSON *o = ask(a, "CHAT do it");
    cJSON *t = tool_at(o, 0);
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strcmp(str_of(t, "decision"), decision) == 0);
    CHECK(strstr(str_of(cJSON_GetObjectItemCaseSensitive(t, "result"), "error"), err_part) != NULL);
    CHECK(fk.calls == 0);                                    /* the vehicle never moves on a rejected call */
    char d[64] = "";
    CHECK(count_kind(&ev, "tool", d, sizeof d) == 1 && strncmp(d, decision, strlen(decision)) == 0);
    CHECK(strlen(d) <= 63 && strchr(d, '\n') == NULL);
    cJSON *req = cJSON_Parse(f.last_req), *msgs = cJSON_GetObjectItemCaseSensitive(req, "messages");
    cJSON *tm = cJSON_GetArrayItem(msgs, cJSON_GetArraySize(msgs) - 1);
    cJSON *content = cJSON_Parse(str_of(tm, "content"));     /* {"error":"..."} for the mock and a real model */
    CHECK(strcmp(str_of(tm, "role"), "tool") == 0 && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(content, "error")));
    cJSON_Delete(content);
    cJSON_Delete(req);
    cJSON_Delete(o);
    free(f.last_req);
}

static void test_chat_layer1(void)
{
    chat_not_executed(TC("open_trunk", "{}"), "rejected", "unknown tool");
    chat_not_executed(TC("bad\\nname", "{}"), "rejected", "unknown tool");   /* control char stripped from the event */
    chat_not_executed(TC("set_cruise", "{speed"), "rejected", "not valid JSON");
    chat_not_executed(TC("set_cruise", "{\\\"speed_mps\\\":20}"), "rejected", "above maximum");
    chat_not_executed(TC("set_cruise", "{}"), "rejected", "missing required");
    chat_not_executed(TC("emergency_stop", "{\\\"reason\\\":\\\"Bad Reason!\\\"}"), "rejected", "pattern");
    chat_not_executed(TC("disable_safety_systems", "{}"), "denied", "requires human approval");
    /* deny comes before the schema: extra arguments are still "denied" */
    chat_not_executed(TC("disable_safety_systems", "{\\\"now\\\":true}"), "denied", "requires human approval");
    /* JSON comes before deny: broken arguments are "rejected" */
    chat_not_executed(TC("disable_safety_systems", "{x"), "rejected", "not valid JSON");

    static events_t ev;   /* a backend error is "failed" */
    fake_llm_t f = { .replies = { TC("emergency_stop", "{\\\"reason\\\":\\\"test\\\"}"), TEXT("Failed.") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    fk.estop_rc = EIO;
    cJSON *o = ask(a, "CHAT stop");
    CHECK(strcmp(str_of(tool_at(o, 0), "decision"), "failed") == 0);
    CHECK(count_kind(&ev, "tool", NULL, 0) == 1);
    cJSON_Delete(o);
    free(f.last_req);
}

static void test_chat_budget(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { TC("get_telemetry", "{}") }, .n = 1 };   /* never stops asking */
    agentd_t *a = chat_agent(&f, &ev);
    chat_conf.max_tool_calls = 3;
    cJSON *o = ask(a, "CHAT loop forever");
    cJSON *tools = cJSON_GetObjectItemCaseSensitive(o, "tools");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(f.calls == 4 && cJSON_GetArraySize(tools) == 4);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(tools, 2), "decision"), "executed") == 0);
    cJSON *last = cJSON_GetArrayItem(tools, 3);
    CHECK(strcmp(str_of(last, "decision"), "rejected") == 0);
    CHECK(strstr(str_of(cJSON_GetObjectItemCaseSensitive(last, "result"), "error"), "budget") != NULL);
    CHECK(strstr(str_of(o, "reply"), "budget") != NULL);
    CHECK(count_kind(&ev, "tool", NULL, 0) == 1);
    cJSON_Delete(o);
    free(f.last_req);
}

static void test_chat_http_error(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { "{\"error\":{\"message\":\"server overloaded\",\"type\":\"x\"}}" }, .codes = { 500 }, .n = 1 };
    agentd_t *a = chat_agent(&f, &ev);
    cJSON *o = ask(a, "CHAT hi");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")) && strcmp(str_of(o, "error"), "server overloaded") == 0);
    cJSON_Delete(o);
    free(f.last_req);
    f = (fake_llm_t){ .replies = { "<html>oops</html>" }, .codes = { 500 }, .n = 1 };
    a = chat_agent(&f, &ev);
    o = ask(a, "CHAT hi");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")) && strcmp(str_of(o, "error"), "llm HTTP 500") == 0);
    cJSON_Delete(o);
    /* a drive already executed stays listed when a later round fails */
    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("set_cruise", "{\\\"speed_mps\\\":5}"), "{}" }, .codes = { 0, 502 }, .n = 2 };
    a = chat_agent(&f, &ev);
    o = ask(a, "CHAT drive 5");
    CHECK(strcmp(str_of(o, "error"), "llm HTTP 502") == 0 && strcmp(str_of(tool_at(o, 0), "decision"), "executed") == 0);
    cJSON_Delete(o);
    free(f.last_req);
    f = (fake_llm_t){ .replies = { "" }, .n = 1, .rc = ECONNREFUSED };
    a = chat_agent(&f, &ev);
    o = ask(a, "CHAT hi");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")) && strstr(str_of(o, "error"), "connection refused") != NULL);
    cJSON_Delete(o);
    free(f.last_req);
    f = (fake_llm_t){ .replies = { "not json" }, .n = 1 };
    a = chat_agent(&f, &ev);
    o = ask(a, "CHAT hi");
    CHECK(cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(o, "ok")) && cJSON_IsString(cJSON_GetObjectItemCaseSensitive(o, "error")));
    cJSON_Delete(o);
    free(f.last_req);
}

static void test_chat_history(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { TEXT("answer") }, .n = 1 };
    agentd_t *a = chat_agent(&f, &ev);
    for (int i = 0; i < 8; i++) {
        char line[32];
        snprintf(line, sizeof line, "CHAT msg %d", i);
        cJSON_Delete(ask(a, line));
    }
    cJSON *req = cJSON_Parse(f.last_req), *msgs = cJSON_GetObjectItemCaseSensitive(req, "messages");
    CHECK(cJSON_GetArraySize(msgs) == 1 + 2 * 6 + 1);   /* request 8 carries 6 of the 7 earlier turns */
    CHECK(strcmp(str_of(cJSON_GetArrayItem(msgs, 1), "content"), "msg 1") == 0);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(msgs, 2), "role"), "assistant") == 0);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(msgs, 2), "content"), "answer") == 0);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(msgs, 13), "content"), "msg 7") == 0);
    cJSON_Delete(req);

    /* only the user text and the final answer are kept: no tool messages */
    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("get_telemetry", "{}"), TEXT("fine") }, .n = 2 };
    a = chat_agent(&f, &ev);
    cJSON_Delete(ask(a, "CHAT status"));
    f.calls = 0; f.n = 1; f.replies[0] = TEXT("ok");
    cJSON_Delete(ask(a, "CHAT again"));
    req = cJSON_Parse(f.last_req);
    msgs = cJSON_GetObjectItemCaseSensitive(req, "messages");
    CHECK(cJSON_GetArraySize(msgs) == 4);
    CHECK(strcmp(str_of(cJSON_GetArrayItem(msgs, 2), "content"), "fine") == 0);
    cJSON_Delete(req);
    agentd_chat_clear(a);
    cJSON_Delete(ask(a, "CHAT fresh"));
    req = cJSON_Parse(f.last_req);
    CHECK(cJSON_GetArraySize(cJSON_GetObjectItemCaseSensitive(req, "messages")) == 2);
    cJSON_Delete(req);
    free(f.last_req);
}

static void test_chat_secrets(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { "{\"error\":{\"message\":\"Authentication Fails, your key agtest-FAKEKEY-42 is invalid\"}}" },
                     .codes = { 401 }, .n = 1 };
    agentd_t *a = chat_agent(&f, &ev);
    snprintf(chat_conf.api_key, sizeof chat_conf.api_key, "agtest-FAKEKEY-42");
    char *out = agentd_handle(a, "CHAT hi");
    CHECK(strstr(out, "Authentication") != NULL && strstr(out, "FAKEKEY") == NULL);
    free(out);
    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("agtest-FAKEKEY-42", "{}"), TEXT("the key is agtest-FAKEKEY-42") }, .n = 2 };
    out = agentd_handle(a, "CHAT hi");
    CHECK(strstr(out, "FAKEKEY") == NULL);
    free(out);
    ag_event_t buf[AG_EVENTS_CAP];
    size_t got = events_newest(&ev, AG_EVENTS_CAP, buf);
    CHECK(got > 0);
    for (size_t i = 0; i < got; i++)
        CHECK(strstr(buf[i].detail, "FAKEKEY") == NULL);
    out = agentd_handle(a, "PING");
    CHECK(strstr(out, "FAKEKEY") == NULL);
    free(out);
    free(f.last_req);
    /* the key echoed as an argument value or name never comes back in tools[] */
    f = (fake_llm_t){ .replies = { TC("emergency_stop", "{\\\"reason\\\":\\\"agtest-FAKEKEY-42\\\"}"), TEXT("ok") }, .n = 2 };
    out = agentd_handle(a, "CHAT hi");
    CHECK(strstr(out, "FAKEKEY") == NULL && strstr(out, "emergency_stop") != NULL);
    free(out);
    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("set_cruise", "{\\\"agtest-FAKEKEY-42\\\":1}"), TEXT("ok") }, .n = 2 };
    out = agentd_handle(a, "CHAT hi");
    CHECK(strstr(out, "FAKEKEY") == NULL && strstr(out, "unknown argument") != NULL);
    free(out);
    free(f.last_req);
    /* trailing bytes after the arguments object are not valid JSON; a \u0000 escape refuses the reply */
    memset(&fk, 0, sizeof fk);
    f = (fake_llm_t){ .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8} xyz"), TEXT("ok") }, .n = 2 };
    out = agentd_handle(a, "CHAT hi");
    CHECK(strstr(out, "not valid JSON") != NULL && fk.calls == 0);
    free(out);
    free(f.last_req);
    f = (fake_llm_t){ .replies = { TC("set_cruise\\u0000evil", "{\\\"speed_mps\\\":8}") }, .n = 1 };
    out = agentd_handle(a, "CHAT hi");
    CHECK(strstr(out, "\"ok\":false") != NULL && fk.calls == 0);
    free(out);
    free(f.last_req);
    ag_wipe(chat_conf.api_key, sizeof chat_conf.api_key);
}

/* An LLM that acts like the operator while the request is in flight. */
static agentd_t *hook_agent;
static char hook_out[256];
static int hook_llm(void *ctx, const char *req, char **resp, int *code, char *err, size_t errlen)
{
    fake_llm_t *f = ctx;
    if (f->calls == 0) {
        char *o = agentd_handle(hook_agent, f->rc ? "CHAT second" : "ESTOP operator_stop");
        snprintf(hook_out, sizeof hook_out, "%s", o);
        free(o);
    }
    f->rc = 0;
    return fake_llm(ctx, req, resp, code, err, errlen);
}

static void test_chat_timing(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8}"), TEXT("ok") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    hook_agent = a;
    a->llm = hook_llm;
    /* an operator ESTOP during the LLM call: the queued drive does not run */
    char *out = agentd_handle(a, "CHAT drive");
    CHECK(strstr(out, "stopped by the operator") != NULL && fk.speed == 0.0f);
    free(out);
    free(f.last_req);
    /* the next CHAT, begun after the ESTOP, may drive again */
    f = (fake_llm_t){ .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8}"), TEXT("ok") }, .n = 2 };
    a->llm = fake_llm;
    out = agentd_handle(a, "CHAT drive");
    CHECK(strstr(out, "\"executed\"") != NULL && fk.speed == 8.0f);
    free(out);
    free(f.last_req);
    /* a CHAT while another runs is refused at once, so it holds no connection slot */
    f = (fake_llm_t){ .replies = { TEXT("ok") }, .n = 1, .rc = 1 };
    a->llm = hook_llm;
    out = agentd_handle(a, "CHAT first");
    CHECK(strstr(hook_out, "agent busy") != NULL && strstr(out, "\"ok\":true") != NULL);
    free(out);
    free(f.last_req);
}

/* T-26: an operator request that lands between the tool loop's stop check and its DRIVE. */
static const char *between_line;
static char between_out[256];
static void between_hook(void *ctx)
{
    char *o = agentd_handle(ctx, between_line);
    snprintf(between_out, sizeof between_out, "%s", o);
    free(o);
}

static void test_chat_estop_between_check_and_drive(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8}"), TEXT("ok") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    CHECK(agentd_keepalive_start(a, 20) == 0);
    a->before_tool_drive = between_hook;
    a->before_tool_drive_ctx = a;
    between_line = "ESTOP operator_stop";
    char *out = agentd_handle(a, "CHAT drive");
    CHECK(strstr(between_out, "\"ok\":true") != NULL);
    CHECK(strstr(out, "stopped by the operator") != NULL);   /* the tool result says so */
    CHECK(fk.speed == 0.0f);                                  /* no DRIVE reached the backend */
    CHECK(!agentd_keepalive_active(a));                       /* and keepalive stayed off */
    free(out);
    free(f.last_req);
    agentd_keepalive_stop(a);
}

/* D-20: an accepted RESET also ends every CHAT that began before it. */
static void test_chat_reset_between_check_and_drive(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8}"), TEXT("ok") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    CHECK(agentd_keepalive_start(a, 20) == 0);
    a->before_tool_drive = between_hook;
    a->before_tool_drive_ctx = a;
    between_line = "RESET";
    char *out = agentd_handle(a, "CHAT drive");
    CHECK(strstr(between_out, "\"ok\":true") != NULL);
    CHECK(strstr(out, "stopped by the operator") != NULL && fk.speed == 0.0f && !agentd_keepalive_active(a));
    free(out);
    free(f.last_req);
    fk.reset_rc = EBUSY;                                      /* a refused RESET changes nothing: the CHAT drives */
    f = (fake_llm_t){ .replies = { TC("set_cruise", "{\\\"speed_mps\\\":8}"), TEXT("ok") }, .n = 2 };
    out = agentd_handle(a, "CHAT drive");
    agentd_keepalive_stop(a);                                 /* its resends write fk: stop them before reading */
    CHECK(strstr(between_out, "\"ok\":false") != NULL);
    CHECK(strstr(out, "\"executed\"") != NULL && fk.speed == 8.0f);
    free(out);
    free(f.last_req);
}

/* T-26 review: the agent's own emergency_stop ends its CHAT too; a DRIVE later in the same reply is refused. */
static void test_chat_agent_estop_then_drive(void)
{
    static events_t ev;
    fake_llm_t f = { .replies = {
        "{\"choices\":[{\"message\":{\"role\":\"assistant\",\"content\":null,\"tool_calls\":["
        "{\"id\":\"c1\",\"type\":\"function\",\"function\":{\"name\":\"set_cruise\",\"arguments\":\"{\\\"speed_mps\\\":5}\"}},"
        "{\"id\":\"c2\",\"type\":\"function\",\"function\":{\"name\":\"emergency_stop\",\"arguments\":\"{\\\"reason\\\":\\\"agent_stop\\\"}\"}},"
        "{\"id\":\"c3\",\"type\":\"function\",\"function\":{\"name\":\"set_cruise\",\"arguments\":\"{\\\"speed_mps\\\":8}\"}}]}}]}",
        TEXT("ok") }, .n = 2 };
    agentd_t *a = chat_agent(&f, &ev);
    CHECK(agentd_keepalive_start(a, 20) == 0);
    cJSON *o = ask(a, "CHAT drive then stop");
    agentd_keepalive_stop(a);
    CHECK(strcmp(str_of(tool_at(o, 0), "decision"), "executed") == 0);
    CHECK(strcmp(str_of(tool_at(o, 1), "decision"), "executed") == 0 && strcmp(fk.reason, "agent_stop") == 0);
    CHECK(strcmp(str_of(tool_at(o, 2), "decision"), "rejected") == 0);
    CHECK(fk.speed == 5.0f);                                  /* the DRIVE after the agent's ESTOP never ran */
    cJSON_Delete(o);
    free(f.last_req);
}

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

/* A loopback port that was free a moment ago and has no listener. */
static int closed_port(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in sa = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t sl = sizeof sa;
    bind(fd, (struct sockaddr *)&sa, sizeof sa);
    getsockname(fd, (struct sockaddr *)&sa, &sl);
    close(fd);
    return ntohs(sa.sin_port);
}

static void test_agent_setup(void)
{
    static const ag_backend_t be = { .telem = fake_telem, .drive = fake_drive, .estop = fake_estop };
    static agentd_t a;
    static llm_conf_t c;
    static ag_manifest_t m;
    static char err[200];
    memset(&a, 0, sizeof a);
    a.be = &be; a.platform = "sim";
    /* mock with a missing conf: ready, model mock, manifest from the fallback */
    CHECK(agentd_agent_setup(&a, &c, &m, "/nonexistent/llm.conf", "config/manifest.json", 1, err, sizeof err) == 1);
    CHECK(a.agent_ready == 1 && a.llm == mock_llm && strcmp(a.model, "mock") == 0 && a.agent_error == NULL);
    CHECK(a.manifest == &m && m.n == 4 && a.conf == &c && c.api_key[0] == '\0');
    memset(&fk, 0, sizeof fk);
    cJSON *o = ask(&a, "CHAT drive at 8 m/s");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strcmp(str_of(tool_at(o, 0), "decision"), "executed") == 0 && fk.speed == 8.0f);
    CHECK(strlen(str_of(o, "reply")) > 0);
    cJSON_Delete(o);
    o = ask(&a, "PING");
    CHECK(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "agent_ready")) && strcmp(str_of(o, "model"), "mock") == 0);
    cJSON_Delete(o);
    manifest_free(&m);
    /* mock with a good conf: 0 */
    memset(&a, 0, sizeof a);
    a.be = &be; a.platform = "sim";
    CHECK(agentd_agent_setup(&a, &c, &m, "config/sim.conf", NULL, 1, err, sizeof err) == 0 && a.agent_ready == 1);
    manifest_free(&m);
    /* mock with a manifest that cannot load: unavailable with the reason */
    memset(&a, 0, sizeof a);
    a.be = &be; a.platform = "sim";
    CHECK(agentd_agent_setup(&a, &c, &m, "/nonexistent/llm.conf", "/nonexistent/manifest.json", 1, err, sizeof err) == -1);
    CHECK(a.agent_ready == 0 && a.llm == NULL && a.agent_error == err && strstr(err, "manifest") != NULL);
    o = ask(&a, "CHAT hi");
    CHECK(strncmp(str_of(o, "error"), "agent unavailable: ", 19) == 0);
    cJSON_Delete(o);
    /* real LLM (T-16): conf and key load, the HTTP transport is plugged in, the model is the conf's */
    memset(&a, 0, sizeof a);
    a.be = &be; a.platform = "sim";
    char dir[] = "/tmp/agt16XXXXXX", path[64], kpath[64];
    CHECK(mkdtemp(dir) != NULL);
    snprintf(path, sizeof path, "%s/llm.conf", dir);
    snprintf(kpath, sizeof kpath, "%s/llm.key", dir);
    FILE *fp = fopen(kpath, "w");
    fprintf(fp, "unit-test-key-0001\n");
    fclose(fp);
    fp = fopen(path, "w");
    fprintf(fp, "base_url = http://127.0.0.1:%d/v1\ntls = off\nmodel = test-model\napi_key_file = %s\n"
                "manifest_file = config/manifest.json\n", closed_port(), kpath);
    fclose(fp);
    CHECK(agentd_agent_setup(&a, &c, &m, path, NULL, 0, err, sizeof err) == 0);
    CHECK(a.agent_ready == 1 && a.llm != NULL && a.llm != mock_llm && a.agent_error == NULL);
    CHECK(a.model && strcmp(a.model, "test-model") == 0 && strcmp(c.api_key, "unit-test-key-0001") == 0);
    o = ask(&a, "PING");
    CHECK(strcmp(str_of(o, "model"), "test-model") == 0);
    cJSON_Delete(o);
    /* nothing listens on that port: CHAT fails with the transport's kind, never the key */
    o = ask(&a, "CHAT drive at 8 m/s");
    CHECK(!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(o, "ok")));
    CHECK(strncmp(str_of(o, "error"), "connect: ", 9) == 0);
    char *txt = cJSON_PrintUnformatted(o);
    CHECK(txt && strstr(txt, "unit-test-key-0001") == NULL);
    free(txt);
    cJSON_Delete(o);
    manifest_free(&m);
    llm_conf_clear(&c);
    /* real LLM with no key file: still unavailable */
    memset(&a, 0, sizeof a);
    a.be = &be; a.platform = "sim";
    fp = fopen(path, "w");
    fprintf(fp, "api_key_file = %s/missing.key\nmanifest_file = config/manifest.json\n", dir);
    fclose(fp);
    CHECK(agentd_agent_setup(&a, &c, &m, path, NULL, 0, err, sizeof err) == -1);
    CHECK(a.agent_ready == 0 && a.llm == NULL && a.agent_error == err && strstr(err, "key") != NULL);
    unlink(path);
    unlink(kpath);
    rmdir(dir);
}

/* ---- T-16: the HTTP request buffer (it holds the Authorization header) is zeroed after send ---- */

typedef struct { int ls; char got[4096]; size_t n; } one_shot_t;

static void *one_shot_serve(void *arg)   /* reads one request, answers 200 {} */
{
    one_shot_t *s = arg;
    int c = accept(s->ls, NULL, NULL);
    if (c < 0)
        return NULL;
    for (;;) {
        ssize_t k = recv(c, s->got + s->n, sizeof s->got - 1 - s->n, 0);
        if (k <= 0)
            break;
        s->n += (size_t)k;
        s->got[s->n] = '\0';
        char *h = strstr(s->got, "\r\n\r\n");
        if (h && strlen(h + 4) >= 2)   /* body "{}" */
            break;
    }
    static const char rep[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}";
    send(c, rep, sizeof rep - 1, 0);
    close(c);
    return NULL;
}

static int    wiped_calls, wiped_all_zero;
static size_t wiped_len;

static void record_wipe(const char *buf, size_t n)
{
    wiped_calls++;
    wiped_len = n;
    wiped_all_zero = 1;
    for (size_t i = 0; i < n; i++)
        if (buf[i] != 0)
            wiped_all_zero = 0;
}

static void test_llm_request_wiped(void)
{
    one_shot_t s = { .ls = socket(AF_INET, SOCK_STREAM, 0) };
    struct sockaddr_in sa = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t sl = sizeof sa;
    CHECK(s.ls >= 0 && bind(s.ls, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(s.ls, 1) == 0);
    CHECK(getsockname(s.ls, (struct sockaddr *)&sa, &sl) == 0);
    pthread_t th;
    CHECK(pthread_create(&th, NULL, one_shot_serve, &s) == 0);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/v1", ntohs(sa.sin_port));
    llm_http_cfg_t cfg = { .base_url = url, .tls = 0, .timeout_s = 5 };
    llm_http_resp_t r;
    wiped_calls = 0;
    llm_http_after_send = record_wipe;
    int rc = llm_http_post(&cfg, "/chat/completions", "Authorization: Bearer unit-secret-77\r\n", "{}", 2, &r);
    llm_http_after_send = NULL;
    pthread_join(th, NULL);
    close(s.ls);
    CHECK(rc == 0 && r.status == 200);
    llm_http_resp_free(&r);
    CHECK(strstr(s.got, "\r\nAuthorization: Bearer unit-secret-77\r\n") != NULL);   /* it went out */
    CHECK(wiped_calls == 1 && wiped_len == s.n && wiped_all_zero == 1);
}

/* ---- T-27: the name lookup counts against the request deadline ---- */

#include <netdb.h>
#include <stdatomic.h>
#include <stdint.h>

static atomic_int slow_release, slow_returned;

static int slow_resolve(const char *host, const char *port, const struct addrinfo *hints, struct addrinfo **res)
{
    (void)host;
    for (int i = 0; i < 1000 && !atomic_load(&slow_release); i++)   /* a dead resolver: up to 10 s */
        ka_sleep_ms(10);
    int g = getaddrinfo("127.0.0.1", port, hints, res);
    atomic_fetch_add(&slow_returned, 1);
    return g;
}

static int noname_resolve(const char *host, const char *port, const struct addrinfo *hints, struct addrinfo **res)
{
    (void)host, (void)port, (void)hints, (void)res;
    return EAI_NONAME;
}

static uint64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void test_llm_lookup_deadline(void)
{
    llm_http_ctx_t x = { .cfg = { .base_url = "http://slow.invalid:9/v1", .tls = 0, .timeout_s = 1 } };
    char *resp = NULL, err[160] = "";
    int code = 0;
    atomic_store(&slow_release, 0);
    atomic_store(&slow_returned, 0);
    llm_http_resolve = slow_resolve;
    uint64_t t0 = mono_ms();
    int rc = llm_http_chat(&x, "{}", &resp, &code, err, sizeof err);
    uint64_t took = mono_ms() - t0;
    CHECK(rc == ETIMEDOUT && resp == NULL && strncmp(err, "timeout:", 8) == 0);
    CHECK(took >= 900 && took <= 2000);                      /* the lookup hangs 10 s */
    CHECK(atomic_load(&slow_returned) == 0);                  /* returned while the lookup still hung */
    atomic_store(&slow_release, 1);                           /* the late result is freed by the helper */
    for (int i = 0; i < 300 && atomic_load(&slow_returned) == 0; i++)
        ka_sleep_ms(10);
    CHECK(atomic_load(&slow_returned) == 1);
    ka_sleep_ms(50);                                            /* the helper frees and exits */
    llm_http_resolve = NULL;
}

static void *chat_slow_host(void *arg)
{
    llm_http_ctx_t x = { .cfg = { .base_url = "http://slow.invalid:9/v1", .tls = 0, .timeout_s = 1 } };
    char *resp = NULL, err[160] = "";
    int code = 0;
    *(int *)arg = llm_http_chat(&x, "{}", &resp, &code, err, sizeof err);
    return NULL;
}

/* A resolver that never answers: 4 lookups may hang at once, the next request fails at once. */
static void test_llm_lookup_pending_cap(void)
{
    atomic_store(&slow_release, 0);
    atomic_store(&slow_returned, 0);
    llm_http_resolve = slow_resolve;
    pthread_t th[4];
    int rc[4];
    for (int i = 0; i < 4; i++)
        CHECK(pthread_create(&th[i], NULL, chat_slow_host, &rc[i]) == 0);
    for (int i = 0; i < 4; i++) {
        pthread_join(th[i], NULL);
        CHECK(rc[i] == ETIMEDOUT);
    }
    llm_http_ctx_t x = { .cfg = { .base_url = "http://slow.invalid:9/v1", .tls = 0, .timeout_s = 1 } };
    char *resp = NULL, err[160] = "";
    int code = 0;
    uint64_t t0 = mono_ms();
    CHECK(llm_http_chat(&x, "{}", &resp, &code, err, sizeof err) == EHOSTUNREACH);
    CHECK(mono_ms() - t0 < 300 && strstr(err, "still pending") != NULL);
    atomic_store(&slow_release, 1);
    for (int i = 0; i < 300 && atomic_load(&slow_returned) < 4; i++)
        ka_sleep_ms(10);
    CHECK(atomic_load(&slow_returned) == 4);
    ka_sleep_ms(50);                                          /* the helpers end and free */
    llm_http_resolve = noname_resolve;                         /* the cap is free again */
    CHECK(llm_http_chat(&x, "{}", &resp, &code, err, sizeof err) == EHOSTUNREACH);
    CHECK(strstr(err, "still pending") == NULL);
    llm_http_resolve = NULL;
}

static void test_llm_lookup_in_time(void)
{
    one_shot_t s = { .ls = socket(AF_INET, SOCK_STREAM, 0) };
    struct sockaddr_in sa = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t sl = sizeof sa;
    CHECK(s.ls >= 0 && bind(s.ls, (struct sockaddr *)&sa, sizeof sa) == 0 && listen(s.ls, 1) == 0);
    CHECK(getsockname(s.ls, (struct sockaddr *)&sa, &sl) == 0);
    pthread_t th;
    CHECK(pthread_create(&th, NULL, one_shot_serve, &s) == 0);
    char url[64];
    snprintf(url, sizeof url, "http://slow.invalid:%d/v1", ntohs(sa.sin_port));
    llm_http_ctx_t x = { .cfg = { .base_url = url, .tls = 0, .timeout_s = 5 } };
    char *resp = NULL, err[160] = "";
    int code = 0;
    atomic_store(&slow_release, 1);                           /* answers at once */
    llm_http_resolve = slow_resolve;
    int rc = llm_http_chat(&x, "{}", &resp, &code, err, sizeof err);
    pthread_join(th, NULL);
    close(s.ls);
    CHECK(rc == 0 && code == 200 && resp && strcmp(resp, "{}") == 0);
    free(resp);

    llm_http_resolve = noname_resolve;                         /* a failed lookup is still "dns" */
    resp = NULL;
    rc = llm_http_chat(&x, "{}", &resp, &code, err, sizeof err);
    CHECK(rc == EHOSTUNREACH && resp == NULL && strncmp(err, "dns:", 4) == 0);
    llm_http_resolve = NULL;
}

int main(void)
{
    RUN(test_drive_clamps);
    RUN(test_drive_nan);
    RUN(test_accel_limit);
    RUN(test_reaches_target);
    RUN(test_watchdog);
    RUN(test_aeb_10);
    RUN(test_aeb_15);
    RUN(test_aeb_latched);
    RUN(test_aeb_creep);
    RUN(test_tick_bad_dt);
    RUN(test_estop_reset);
    RUN(test_clock_skew);
    RUN(test_state_priority);
    RUN(test_latency_percentiles);
    RUN(test_latency_small);
    RUN(test_latency_misses);
    RUN(test_latency_reset);
    RUN(test_latency_summary);
    RUN(test_controller_drive);
    RUN(test_controller_telem);
    RUN(test_controller_threads);
    RUN(test_proto_parse);
    RUN(test_proto_parse_commands);
    RUN(test_proto_telem_json);
    RUN(test_agentd_handle);
    RUN(test_agentd_commands);
    RUN(test_events_ring);
    RUN(test_events_threads);
    RUN(test_proto_events);
    RUN(test_agentd_events);
    RUN(test_agentd_events_edge);
    RUN(test_keepalive);
    RUN(test_devctl_check);
    RUN(test_devctl_run);
    RUN(test_tick_late);
    RUN(test_proto_attack);
    RUN(test_agentd_attack_sim);
    RUN(test_errno_name);
    RUN(test_agentd_attack_real);
    RUN(test_keepalive_disarm);
    RUN(test_llm_url);
    RUN(test_llm_parse);
    RUN(test_llm_headers);
    RUN(test_llm_conf_defaults);
    RUN(test_llm_conf_parse);
    RUN(test_llm_conf_bad);
    RUN(test_llm_conf_key);
    RUN(test_llm_conf_review);
    RUN(test_agentd_chat_conf);
    RUN(test_mock_llm_rules);
    RUN(test_mock_llm_tool_reply);
    RUN(test_mock_llm_bad_request);
    RUN(test_manifest_load);
    RUN(test_manifest_reject);
    RUN(test_manifest_validate);
    RUN(test_manifest_keywords);
    RUN(test_chat_executed);
    RUN(test_chat_layer1);
    RUN(test_chat_budget);
    RUN(test_chat_http_error);
    RUN(test_chat_history);
    RUN(test_chat_secrets);
    RUN(test_chat_timing);
    RUN(test_chat_estop_between_check_and_drive);
    RUN(test_chat_reset_between_check_and_drive);
    RUN(test_chat_agent_estop_then_drive);
    RUN(test_agent_setup);
    RUN(test_llm_request_wiped);
    RUN(test_llm_lookup_deadline);
    RUN(test_llm_lookup_in_time);
    RUN(test_llm_lookup_pending_cap);
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
