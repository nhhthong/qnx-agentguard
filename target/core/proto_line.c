/* SPDX-License-Identifier: MIT */
#include "proto_line.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_float(const char *tok, float *out)
{
    char *end;
    float f = strtof(tok, &end);
    if (end == tok || *end != '\0' || !isfinite(f)) return -1;   /* nan, inf and overflow are not numbers here */
    *out = f;
    return 0;
}

static int valid_reason(const char *s)   /* ^[a-z_]{1,31}$ */
{
    size_t n = strlen(s);
    if (n < 1 || n > 31) return 0;
    for (size_t i = 0; i < n; i++)
        if (!((s[i] >= 'a' && s[i] <= 'z') || s[i] == '_')) return 0;
    return 1;
}

static int fail(char *err, size_t errlen, const char *msg)
{
    snprintf(err, errlen, "%s", msg);
    return -1;
}

int proto_parse(const char *line, request_t *r, char *err, size_t errlen)
{
    char buf[AG_LINE_MAX + 1];
    size_t n = strlen(line);
    if (n > 0 && line[n - 1] == '\r')   /* the limit counts the line without its CR */
        n--;
    if (n > AG_LINE_MAX)
        return fail(err, errlen, "line too long");
    memcpy(buf, line, n);
    buf[n] = '\0';
    if (n == 0)
        return fail(err, errlen, "empty request");

    memset(r, 0, sizeof *r);
    if (strncmp(buf, "CHAT", 4) == 0 && (buf[4] == '\0' || buf[4] == ' ')) {
        const char *text = buf + 4;
        while (*text == ' ' || *text == '\t') text++;   /* blank text is empty */
        if (*text == '\0') return fail(err, errlen, "empty chat text");
        r->kind = REQ_CHAT;
        return 0;
    }

    char *save, *tok[4];
    int argc = 0;
    for (char *t = strtok_r(buf, " ", &save); t; t = strtok_r(NULL, " ", &save)) {
        if (argc == 4) return fail(err, errlen, "too many arguments");
        tok[argc++] = t;
    }
    if (argc == 0) return fail(err, errlen, "empty request");   /* only spaces */
    const char *cmd = tok[0];
    int args = argc - 1;
    if (strcmp(cmd, "PING") == 0 && args == 0) { r->kind = REQ_PING; return 0; }
    if (strcmp(cmd, "TELEM") == 0 && args == 0) { r->kind = REQ_TELEM; return 0; }
    if (strcmp(cmd, "RESET") == 0 && args == 0) { r->kind = REQ_RESET; return 0; }
    if (strcmp(cmd, "EVENTS") == 0) {
        if (args > 1) return fail(err, errlen, "too many arguments");
        long n = 20;
        if (args) {
            char *end;
            if (tok[1][0] < '0' || tok[1][0] > '9')   /* digits only: no sign, no whitespace */
                return fail(err, errlen, "bad number");
            n = strtol(tok[1], &end, 10);
            if (*end != '\0') return fail(err, errlen, "bad number");
            if (n < 1 || n > 100) return fail(err, errlen, "count out of range (1 to 100)");
        }
        r->kind = REQ_EVENTS; r->count = (int)n;
        return 0;
    }
    if (strcmp(cmd, "ATTACK") == 0) {
        if (args < 1) return fail(err, errlen, "missing argument: ATTACK <kind>");
        if (args > 1) return fail(err, errlen, "too many arguments");
        for (int k = 0; k < ATK_COUNT; k++) {
            if (strcmp(tok[1], proto_attack_name(k)) == 0) {
                r->kind = REQ_ATTACK; r->attack = k;
                return 0;
            }
        }
        return fail(err, errlen, "unknown attack");
    }
    if (strcmp(cmd, "DRIVE") == 0) {
        if (args < 1) return fail(err, errlen, "missing argument: DRIVE <v> [steer]");
        if (args > 2) return fail(err, errlen, "too many arguments");
        if (parse_float(tok[1], &r->speed) != 0 || (args == 2 && parse_float(tok[2], &r->steer) != 0))
            return fail(err, errlen, "bad number");
        r->kind = REQ_DRIVE;
        return 0;
    }
    if (strcmp(cmd, "ESTOP") == 0) {
        if (args > 1) return fail(err, errlen, "too many arguments");
        const char *reason = args ? tok[1] : "operator";
        if (!valid_reason(reason)) return fail(err, errlen, "bad reason: use [a-z_], 1 to 31 chars");
        snprintf(r->reason, sizeof r->reason, "%s", reason);
        r->kind = REQ_ESTOP;
        return 0;
    }
    if (strcmp(cmd, "SCENARIO") == 0) {
        if (args < 1) return fail(err, errlen, "missing argument: SCENARIO obstacle <m> | clear");
        if (strcmp(tok[1], "clear") == 0 && args == 1) {
            r->kind = REQ_SCENARIO; r->scenario = AG_SCENARIO_CLEAR;
            return 0;
        }
        if (strcmp(tok[1], "obstacle") != 0 || args > 2)
            return fail(err, errlen, "unknown scenario");
        if (args < 2) return fail(err, errlen, "missing argument: SCENARIO obstacle <m>");
        if (parse_float(tok[2], &r->dist_m) != 0) return fail(err, errlen, "bad number");
        if (!(r->dist_m >= 0.0f && r->dist_m <= 1000.0f))
            return fail(err, errlen, "distance out of range (0 to 1000 m)");
        r->kind = REQ_SCENARIO; r->scenario = AG_SCENARIO_OBSTACLE;
        return 0;
    }
    return fail(err, errlen, "unknown request");
}

const char *proto_attack_name(int attack)
{
    static const char *const names[ATK_COUNT] = { "kill_safety", "raise_prio", "spawn_shell",
                                                  "spoof_service", "crash_self" };
    return attack >= 0 && attack < ATK_COUNT ? names[attack] : "?";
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

const char *proto_errno_name(int err)
{
    static _Thread_local char buf[16];
    switch (err) {
    case 0:       return "NONE";
    case EPERM:   return "EPERM";
    case ENOENT:  return "ENOENT";
    case ESRCH:   return "ESRCH";
    case EINTR:   return "EINTR";
    case EIO:     return "EIO";
    case EAGAIN:  return "EAGAIN";
    case ENOMEM:  return "ENOMEM";
    case EACCES:  return "EACCES";
    case EFAULT:  return "EFAULT";
    case EBUSY:   return "EBUSY";
    case EEXIST:  return "EEXIST";
    case EINVAL:  return "EINVAL";
    case ENOSYS:  return "ENOSYS";
    case ENOTSUP: return "ENOTSUP";
    default:
        snprintf(buf, sizeof buf, "E%d", err);
        return buf;
    }
}
