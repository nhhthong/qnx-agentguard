/* SPDX-License-Identifier: MIT */
#include "agentd_core.h"

#include <errno.h>
#include <pthread.h>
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

static char *chat_reply(void)
{
    pthread_mutex_lock(&chat_mu);
    char *r = error_reply("agent unavailable");   /* gd2 plugs the agent in */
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

char *agentd_handle(agentd_t *a, const char *line)
{
    request_t r;
    char err[64];
    if (proto_parse(line, &r, err, sizeof err) != 0)
        return error_reply(err);

    if (r.kind == REQ_CHAT)
        return chat_reply();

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
        proto_telem_json(&t, 0, o);
        break;
    }
    case REQ_DRIVE: {
        ag_drive_t d;
        int rc = a->be->drive(a->be_ctx, r.speed, r.steer, &d);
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
        int rc = r.kind == REQ_ESTOP     ? a->be->estop(a->be_ctx, r.reason)
               : r.kind == REQ_SCENARIO  ? a->be->scenario(a->be_ctx, r.scenario, r.dist_m)
                                         : a->be->reset(a->be_ctx);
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
    case REQ_CHAT:   /* handled above */
        break;
    }
    return finish(o);
}
