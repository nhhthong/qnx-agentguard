/* SPDX-License-Identifier: MIT */
/* TCP 7777 line protocol: request parsing and telemetry JSON (docs/SPEC.md, "Giao thức TCP 7777"). */
#ifndef AG_PROTO_LINE_H
#define AG_PROTO_LINE_H

#include <stddef.h>

#include "agentguard_proto.h"
#include "cJSON.h"

#define AG_LINE_MAX 2048

typedef enum { REQ_PING, REQ_TELEM } req_kind_t;

typedef struct {
    req_kind_t kind;
} request_t;

/* 0 and *r filled on success; -1 and a message in err otherwise. A trailing '\r' is ignored. */
int  proto_parse(const char *line, request_t *r, char *err, size_t errlen);
const char *proto_state_name(int32_t state);
/* Adds the TELEM fields to obj; obstacle_m and last_cmd_age_ms are null when absent. */
void proto_telem_json(const ag_telem_t *t, int keepalive, cJSON *obj);

#endif
