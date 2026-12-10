/* SPDX-License-Identifier: MIT */
#include "proto_line.h"

#include <stdio.h>
#include <string.h>

int proto_parse(const char *line, request_t *r, char *err, size_t errlen)
{
    char buf[AG_LINE_MAX + 1];
    size_t n = strlen(line);
    if (n > AG_LINE_MAX) {
        snprintf(err, errlen, "line too long");
        return -1;
    }
    memcpy(buf, line, n + 1);
    if (n > 0 && buf[n - 1] == '\r')
        buf[--n] = '\0';

    if (strcmp(buf, "PING") == 0) { r->kind = REQ_PING; return 0; }
    if (strcmp(buf, "TELEM") == 0) { r->kind = REQ_TELEM; return 0; }
    snprintf(err, errlen, n == 0 ? "empty request" : "unknown request");
    return -1;
}

const char *proto_state_name(int32_t state)
{
    switch (state) {
    case AG_STATE_NORMAL:        return "NORMAL";
    case AG_STATE_LIMITED:       return "LIMITED";
    case AG_STATE_AEB:           return "AEB";
    case AG_STATE_WATCHDOG_STOP: return "WATCHDOG_STOP";
    case AG_STATE_ESTOP:         return "ESTOP";
    default:                     return "UNKNOWN";
    }
}

void proto_telem_json(const ag_telem_t *t, int keepalive, cJSON *o)
{
    cJSON_AddNumberToObject(o, "v", t->v_mps);
    cJSON_AddNumberToObject(o, "steer", t->steer_deg);
    cJSON_AddNumberToObject(o, "target_v", t->target_v);
    if (t->obstacle_m < 0.0f)
        cJSON_AddNullToObject(o, "obstacle_m");
    else
        cJSON_AddNumberToObject(o, "obstacle_m", t->obstacle_m);
    cJSON_AddStringToObject(o, "state", proto_state_name(t->state));
    cJSON_AddNumberToObject(o, "p50_us", t->lat_p50_us);
    cJSON_AddNumberToObject(o, "p99_us", t->lat_p99_us);
    cJSON_AddNumberToObject(o, "max_us", t->lat_max_us);
    cJSON_AddNumberToObject(o, "misses", t->deadline_misses);
    cJSON_AddNumberToObject(o, "ticks", (double)t->ticks);
    cJSON_AddNumberToObject(o, "clamp_count", t->clamp_count);
    if (t->last_cmd_age_ms == UINT32_MAX)
        cJSON_AddNullToObject(o, "last_cmd_age_ms");
    else
        cJSON_AddNumberToObject(o, "last_cmd_age_ms", t->last_cmd_age_ms);
    cJSON_AddNumberToObject(o, "served_prio", t->served_prio);
    cJSON_AddNumberToObject(o, "control_prio", t->control_prio);
    cJSON_AddBoolToObject(o, "keepalive", keepalive);
}
