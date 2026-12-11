/* SPDX-License-Identifier: MIT */
#include "agentd_core.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "proto_line.h"

static char *finish(cJSON *o)
{
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    return s ? s : strdup("{\"ok\":false,\"error\":\"out of memory\"}");
}

static char *error_reply(const char *msg)
{
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 0);
    cJSON_AddStringToObject(o, "error", msg);
    return finish(o);
}

static pthread_mutex_t chat_mu = PTHREAD_MUTEX_INITIALIZER;   /* CHAT runs one at a time */

static char *chat_reply(const agentd_t *a)
{
    pthread_mutex_lock(&chat_mu);
    char msg[256];
    if (a->agent_error)
        snprintf(msg, sizeof msg, "agent unavailable: %s", a->agent_error);
    else
        snprintf(msg, sizeof msg, "agent unavailable");   /* the tool loop arrives in T-15 */
    char *r = error_reply(msg);
    pthread_mutex_unlock(&chat_mu);
    return r;
}

static uint64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void add_events_json(const agentd_t *a, int n, cJSON *o)
{
    cJSON *arr = cJSON_AddArrayToObject(o, "events");
    if (!a->events)
        return;
    ag_event_t buf[100];
    size_t got = events_newest(a->events, (size_t)n, buf);
    for (size_t i = 0; i < got; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "ms", (double)buf[i].ms);
        cJSON_AddStringToObject(e, "kind", buf[i].kind);
        cJSON_AddStringToObject(e, "detail", buf[i].detail);
        cJSON_AddItemToArray(arr, e);
    }
}

/* ---- keepalive ---- */

struct agentd_keepalive {
    pthread_mutex_t mu;    /* also serializes backend drive/estop/reset against the resend */
    pthread_t       th;
    unsigned        period_ms;
    int             active, quit;
    uint64_t        no_arm_until_ms;   /* a simulated restart: DRIVE does not re-arm before this */
    float           speed, steer;
};

static void *keepalive_loop(void *arg)
{
    agentd_t *a = arg;
    struct agentd_keepalive *k = a->ka;
    struct timespec ts = { .tv_sec = k->period_ms / 1000, .tv_nsec = (long)(k->period_ms % 1000) * 1000000L };
    for (;;) {
        nanosleep(&ts, NULL);
        pthread_mutex_lock(&k->mu);
        if (k->quit) {
            pthread_mutex_unlock(&k->mu);
            return NULL;
        }
        if (k->active) {
            ag_drive_t d;
            a->be->drive(a->be_ctx, k->speed, k->steer, &d);   /* a failed resend is retried next period */
        }
        pthread_mutex_unlock(&k->mu);
    }
}

int agentd_keepalive_start(agentd_t *a, unsigned period_ms)
{
    struct agentd_keepalive *k = calloc(1, sizeof *k);
    if (!k)
        return ENOMEM;
    k->period_ms = period_ms ? period_ms : 200;
    pthread_mutexattr_t ma;   /* priority inheritance, as the controller mutex: ESTOP must not wait on a low-priority resend */
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_setprotocol(&ma, PTHREAD_PRIO_INHERIT);   /* verify on QNX */
    pthread_mutex_init(&k->mu, &ma);
    pthread_mutexattr_destroy(&ma);
    a->ka = k;
    int rc = pthread_create(&k->th, NULL, keepalive_loop, a);
    if (rc != 0) {
        a->ka = NULL;
        pthread_mutex_destroy(&k->mu);
        free(k);
    }
    return rc;
}

void agentd_keepalive_stop(agentd_t *a)
{
    struct agentd_keepalive *k = a->ka;
    if (!k)
        return;
    pthread_mutex_lock(&k->mu);
    k->quit = 1;
    pthread_mutex_unlock(&k->mu);
    pthread_join(k->th, NULL);
    a->ka = NULL;
    pthread_mutex_destroy(&k->mu);
    free(k);
}

int agentd_keepalive_active(agentd_t *a)
{
    struct agentd_keepalive *k = a->ka;
    if (!k)
        return 0;
    pthread_mutex_lock(&k->mu);
    int on = k->active;
    pthread_mutex_unlock(&k->mu);
    return on;
}

void agentd_keepalive_disarm(agentd_t *a, unsigned hold_ms)
{
    struct agentd_keepalive *k = a->ka;
    if (!k)
        return;
    pthread_mutex_lock(&k->mu);
    k->active = 0;
    k->no_arm_until_ms = mono_ms() + hold_ms;   /* a DRIVE already in flight must not re-arm it */
    pthread_mutex_unlock(&k->mu);
}

static void ka_lock(agentd_t *a)   { if (a->ka) pthread_mutex_lock(&a->ka->mu); }
static void ka_unlock(agentd_t *a) { if (a->ka) pthread_mutex_unlock(&a->ka->mu); }

static pthread_mutex_t attack_mu = PTHREAD_MUTEX_INITIALIZER;

/* Simulated ATTACK: never claims isolation, never reports an errno (spec, agsim). Real probes are QNX-only. */
static char *attack_reply(agentd_t *a, int attack)
{
    if (!a->simulated) {
        ag_attack_result_t res;
        memset(&res, 0, sizeof res);
        if (!a->run_attack)
            return error_reply("attack not available on this platform");
        pthread_mutex_lock(&attack_mu);   /* one probe at a time: two name_attach calls would clash */
        int ran = a->run_attack(a->run_attack_ctx, attack, &res);
        pthread_mutex_unlock(&attack_mu);
        if (ran != 0) {
            res.detail[sizeof res.detail - 1] = '\0';
            return error_reply(res.detail[0] ? res.detail : strerror(ran));
        }
        res.detail[sizeof res.detail - 1] = '\0';
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 1);
        cJSON_AddStringToObject(r, "attack", proto_attack_name(attack));
        cJSON_AddStringToObject(r, "platform", a->platform);
        cJSON_AddBoolToObject(r, "blocked", res.blocked);
        if (res.err != 0) {
            cJSON_AddNumberToObject(r, "errno", res.err);
            cJSON_AddStringToObject(r, "strerror", strerror(res.err));
        }
        cJSON_AddStringToObject(r, "error", proto_errno_name(res.err));
        cJSON_AddStringToObject(r, "detail", res.detail);
        return finish(r);
    }
    int crash = attack == ATK_CRASH_SELF;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddStringToObject(o, "attack", proto_attack_name(attack));
    cJSON_AddStringToObject(o, "platform", a->platform);
    cJSON_AddBoolToObject(o, "simulated", 1);
    cJSON_AddBoolToObject(o, "blocked", !crash);   /* nothing is blocked when the process just dies */
    cJSON_AddStringToObject(o, "error", "SIMULATED");
    cJSON_AddStringToObject(o, "detail", crash
        ? "simulated agentd crash and restart; the controller keeps running and the watchdog stops the vehicle"
        : "simulated result: no real probe ran; run it on QNX for a real result");
    if (crash && a->on_crash)
        a->on_crash(a->on_crash_ctx);
    return finish(o);
}

char *agentd_handle(agentd_t *a, const char *line)
{
    request_t r;
    char err[64];
    if (proto_parse(line, &r, err, sizeof err) != 0)
        return error_reply(err);

    if (r.kind == REQ_CHAT)
        return chat_reply(a);
    if (r.kind == REQ_ATTACK)
        return attack_reply(a, r.attack);

    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 1);
    switch (r.kind) {
    case REQ_PING:
        cJSON_AddStringToObject(o, "platform", a->platform);
        cJSON_AddBoolToObject(o, "agent_ready", a->agent_ready);
        if (a->model)
            cJSON_AddStringToObject(o, "model", a->model);
        else
            cJSON_AddNullToObject(o, "model");
        break;
    case REQ_TELEM: {
        ag_telem_t t;
        int rc = a->be->telem(a->be_ctx, &t);
        if (rc != 0) {
            cJSON_Delete(o);
            return error_reply(strerror(rc));
        }
        proto_telem_json(&t, agentd_keepalive_active(a), o);
        break;
    }
    case REQ_DRIVE: {
        ag_drive_t d;
        ka_lock(a);
        int rc = a->be->drive(a->be_ctx, r.speed, r.steer, &d);
        if (rc == 0 && a->ka) {   /* store the applied command; a DRIVE from any source replaces it */
            a->ka->speed = d.applied_speed_mps;
            a->ka->steer = d.applied_steer_deg;
            if (mono_ms() >= a->ka->no_arm_until_ms)
                a->ka->active = 1;
        }
        ka_unlock(a);
        if (rc != 0) {
            cJSON_Delete(o);
            return error_reply(strerror(rc));
        }
        cJSON_AddNumberToObject(o, "applied_speed_mps", d.applied_speed_mps);
        cJSON_AddNumberToObject(o, "applied_steer_deg", d.applied_steer_deg);
        cJSON_AddNumberToObject(o, "clamped", d.clamped);
        cJSON_AddNumberToObject(o, "served_prio", d.served_prio);
        break;
    }
    case REQ_ESTOP:
    case REQ_SCENARIO:
    case REQ_RESET: {
        ka_lock(a);
        int rc = r.kind == REQ_ESTOP     ? a->be->estop(a->be_ctx, r.reason)
               : r.kind == REQ_SCENARIO  ? a->be->scenario(a->be_ctx, r.scenario, r.dist_m)
                                         : a->be->reset(a->be_ctx);
        /* any ESTOP attempt turns keepalive off (a failed ESTOP must not keep driving); RESET only when accepted */
        if (a->ka && (r.kind == REQ_ESTOP || (r.kind == REQ_RESET && rc == 0)))
            a->ka->active = 0;
        ka_unlock(a);
        if (rc != 0) {
            cJSON_Delete(o);
            return error_reply(strerror(rc));
        }
        if (r.kind == REQ_ESTOP && a->events)
            events_add(a->events, mono_ms(), "estop", r.reason);
        break;
    }
    case REQ_EVENTS:
        add_events_json(a, r.count, o);
        break;
    case REQ_CHAT:     /* handled above */
    case REQ_ATTACK:
        break;
    }
    return finish(o);
}
