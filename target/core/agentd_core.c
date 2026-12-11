/* SPDX-License-Identifier: MIT */
#include "agentd_core.h"

#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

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

static char *chat_reply(agentd_t *a)
{
    pthread_mutex_lock(&chat_mu);
    char *r = error_reply(a->agent_ready ? "agent busy" : "agent unavailable");   /* gd2 plugs the agent in */
    pthread_mutex_unlock(&chat_mu);
    return r;
}

char *agentd_handle(agentd_t *a, const char *line)
{
    request_t r;
    char err[64];
    if (proto_parse(line, &r, err, sizeof err) != 0)
        return error_reply(err);

    if (r.kind == REQ_CHAT)
        return chat_reply(a);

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
            return error_reply(r.kind == REQ_RESET && rc == EBUSY ? "vehicle still moving"
                                                                 : strerror(rc));
        }
        break;
    }
    case REQ_CHAT:   /* handled above */
        break;
    }
    return finish(o);
}
