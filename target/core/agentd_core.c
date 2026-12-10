/* SPDX-License-Identifier: MIT */
#include "agentd_core.h"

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

char *agentd_handle(agentd_t *a, const char *line)
{
    request_t r;
    char err[64];
    if (proto_parse(line, &r, err, sizeof err) != 0)
        return error_reply(err);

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
    }
    return finish(o);
}
