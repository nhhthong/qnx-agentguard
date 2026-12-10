/* SPDX-License-Identifier: MIT */
/* Request handling shared by agentd (QNX, devctl backend) and agsim (Linux, direct backend). */
#ifndef AG_AGENTD_CORE_H
#define AG_AGENTD_CORE_H

#include "agentguard_proto.h"

/* How the agent reaches the vehicle. Each returns 0 or an errno value. */
typedef struct {
    int (*telem)(void *ctx, ag_telem_t *t);
} ag_backend_t;

typedef struct {
    const ag_backend_t *be;
    void               *be_ctx;
    const char         *platform;    /* "qnx" or "sim" */
    const char         *model;       /* NULL when no agent is configured */
    int                 agent_ready;
} agentd_t;

/* One request line in, one malloc'd JSON reply out (no trailing newline). Never NULL. */
char *agentd_handle(agentd_t *a, const char *line);

#endif
