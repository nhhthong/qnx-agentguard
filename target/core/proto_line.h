/* SPDX-License-Identifier: MIT */
/* TCP 7777 line protocol: request parsing and telemetry JSON (docs/SPEC.md, "Giao thức TCP 7777"). */
#ifndef AG_PROTO_LINE_H
#define AG_PROTO_LINE_H

#include <stddef.h>

#include "agentguard_proto.h"
#include "cJSON.h"

#define AG_LINE_MAX 2048

typedef enum { REQ_PING, REQ_TELEM, REQ_DRIVE, REQ_ESTOP, REQ_SCENARIO, REQ_RESET,
               REQ_CHAT, REQ_EVENTS, REQ_ATTACK } req_kind_t;

typedef enum { ATK_KILL_SAFETY, ATK_RAISE_PRIO, ATK_SPAWN_SHELL, ATK_SPOOF_SERVICE,
               ATK_CRASH_SELF, ATK_COUNT } attack_kind_t;

typedef struct {
    req_kind_t kind;
    float      speed, steer;   /* DRIVE; steer is 0 when omitted */
    char       reason[32];     /* ESTOP; "operator" when omitted */
    int        scenario;       /* SCENARIO: AG_SCENARIO_CLEAR or AG_SCENARIO_OBSTACLE */
    float      dist_m;         /* SCENARIO obstacle, 0 ... 1000 */
    int        count;          /* EVENTS: 1 ... 100, 20 when omitted */
    int        attack;         /* ATTACK: attack_kind_t */
} request_t;

/* 0 and *r filled on success; -1 and a message in err otherwise. A trailing '\r' is ignored. */
int  proto_parse(const char *line, request_t *r, char *err, size_t errlen);
const char *proto_state_name(int32_t state);
const char *proto_attack_name(int attack);   /* spec name, "?" when out of range */
/* Symbolic name of an errno value ("EPERM"), "NONE" for 0, "E<number>" when unknown. Thread-safe. */
const char *proto_errno_name(int err);
/* Adds the TELEM fields to obj; obstacle_m and last_cmd_age_ms are null when absent. */
void proto_telem_json(const ag_telem_t *t, int keepalive, cJSON *obj);

#endif
