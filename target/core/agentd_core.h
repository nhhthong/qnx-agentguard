/* SPDX-License-Identifier: MIT */
/* Request handling shared by agentd (QNX, devctl backend) and agsim (Linux, direct backend). */
#ifndef AG_AGENTD_CORE_H
#define AG_AGENTD_CORE_H

#include "agentguard_proto.h"
#include "events.h"

/* How the agent reaches the vehicle. Each returns 0 or an errno value. */
typedef struct {
    int (*telem)(void *ctx, ag_telem_t *t);
    int (*drive)(void *ctx, float speed, float steer, ag_drive_t *out);
    int (*estop)(void *ctx, const char *reason);
    int (*scenario)(void *ctx, int kind, float dist_m);   /* AG_SCENARIO_CLEAR or _OBSTACLE */
    int (*reset)(void *ctx);                               /* EBUSY while the vehicle moves */
} ag_backend_t;

/* Result of one real attack probe, measured by the platform hook (never filled in by the core). */
typedef struct {
    int  blocked;        /* 1: the OS refused the operation */
    int  err;            /* errno measured at run time; 0 when the operation succeeded */
    char detail[96];     /* what ran; the reason when the probe could not run */
} ag_attack_result_t;

typedef struct {
    const ag_backend_t *be;
    void               *be_ctx;
    const char         *platform;    /* "qnx" or "sim" */
    const char         *model;       /* NULL when no agent is configured */
    int                 agent_ready;
    const char         *agent_error; /* why the agent is off (llm.conf, key): CHAT says "agent unavailable: <it>".
                                      * Must never contain the API key. NULL: no error. */
    events_t           *events;      /* NULL: nothing is recorded and EVENTS returns an empty list */
    struct agentd_keepalive *ka;  /* NULL until agentd_keepalive_start */
    int                 simulated;   /* 1: ATTACK returns simulated results and touches no real process */
    /* Real ATTACK (simulated == 0). Returns 0 when the probe ran, else an errno and a reason in res->detail.
     * NULL: ATTACK is an error. crash_self registers the death through server_restart_after_reply. */
    int               (*run_attack)(void *ctx, int attack, ag_attack_result_t *res);
    void               *run_attack_ctx;
    void              (*on_crash)(void *ctx);   /* simulated ATTACK crash_self: registers the death, which runs after the reply */
    void               *on_crash_ctx;
} agentd_t;

/* One request line in, one malloc'd JSON reply out (no trailing newline). Never NULL. */
char *agentd_handle(agentd_t *a, const char *line);

/* Keepalive: after a successful DRIVE the applied speed/steer are stored and a thread resends them
 * through the backend every period_ms (spec: 200 ms). A successful ESTOP or RESET stops the resend;
 * the next successful DRIVE re-arms it. Returns 0 or an errno value. */
int  agentd_keepalive_start(agentd_t *a, unsigned period_ms);
void agentd_keepalive_stop(agentd_t *a);       /* joins the thread; for tests and shutdown */
int  agentd_keepalive_active(agentd_t *a);
/* Stops the resend but keeps the thread (safe while the server runs, unlike _stop); a later DRIVE re-arms. */
void agentd_keepalive_disarm(agentd_t *a, unsigned hold_ms);

#endif
