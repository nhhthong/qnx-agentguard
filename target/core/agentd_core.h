/* SPDX-License-Identifier: MIT */
/* Request handling shared by agentd (QNX, devctl backend) and agsim (Linux, direct backend). */
#ifndef AG_AGENTD_CORE_H
#define AG_AGENTD_CORE_H

#include <stdatomic.h>

#include "agentguard_proto.h"
#include "events.h"
#include "llm_conf.h"
#include "manifest.h"
#include "mock_llm.h"

#define AG_CHAT_HISTORY   6      /* turns kept: the user text and the final answer, nothing else */
#define AG_CHAT_TEXT_MAX  2048   /* a CHAT line is at most 2048 bytes */
#define AG_CHAT_REPLY_MAX 1024   /* an answer longer than this is clipped */

typedef struct {
    unsigned epoch;              /* bumped by agentd_chat_clear: a CHAT already running does not write back */
    int      n;                  /* oldest first */
    char     user[AG_CHAT_HISTORY][AG_CHAT_TEXT_MAX];
    char     reply[AG_CHAT_HISTORY][AG_CHAT_REPLY_MAX];
} agentd_history_t;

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
    atomic_uint         stop_gen;    /* bumped by every ESTOP (operator or agent), accepted RESET and agentd_chat_clear: a CHAT that began earlier drives no more */
    int                 simulated;   /* 1: ATTACK returns simulated results and touches no real process */
    /* Real ATTACK (simulated == 0). Returns 0 when the probe ran, else an errno and a reason in res->detail.
     * NULL: ATTACK is an error. crash_self registers the death through server_restart_after_reply. */
    int               (*run_attack)(void *ctx, int attack, ag_attack_result_t *res);
    void               *run_attack_ctx;
    void              (*on_crash)(void *ctx);   /* simulated ATTACK crash_self: registers the death, which runs after the reply */
    void               *on_crash_ctx;
    /* CHAT tool loop. llm NULL: CHAT answers "agent unavailable[: agent_error]". The mock is mock_llm;
     * agentd_agent_setup plugs the real transport (llm_http_chat on conf's endpoint, llm_ctx = a). */
    llm_fn              llm;
    void               *llm_ctx;
    const llm_conf_t   *conf;        /* temperature, max_tool_calls; its api_key is masked in replies. NULL: spec defaults */
    const ag_manifest_t *manifest;   /* tools offered to the LLM and layer-1 checks; NULL: agent unavailable */
    agentd_history_t    hist;        /* guarded inside agentd_core */
    /* Test seam: called in the CHAT tool loop right before a DRIVE tool call runs. NULL in agentd and agsim. */
    void              (*before_tool_drive)(void *ctx);
    void               *before_tool_drive_ctx;
} agentd_t;

/* One request line in, one malloc'd JSON reply out (no trailing newline). Never NULL. */
char *agentd_handle(agentd_t *a, const char *line);

/* Forgets the chat history (a simulated agentd restart); a CHAT still running drives no more. Safe while a CHAT runs. */
void agentd_chat_clear(agentd_t *a);

/* Startup step 3, shared by agentd and agsim: loads llm.conf into conf (and the key unless mock),
 * then the manifest into m from conf->manifest_file, or from manifest_fallback when the conf failed
 * (NULL: the conf default). Sets a->conf, manifest, llm, model, agent_ready and agent_error.
 * mock: model "mock" and mock_llm; a bad conf does not disable the mock. Without mock: model from the conf
 * and the HTTP transport, which sends "Authorization: Bearer <key>" only when there is a key.
 * Returns 0 when the agent is ready, 1 when it is ready but the conf was ignored (reason in err),
 * -1 when it is unavailable (reason in err, also a->agent_error). err must outlive a. */
int agentd_agent_setup(agentd_t *a, llm_conf_t *conf, ag_manifest_t *m, const char *conf_path,
                       const char *manifest_fallback, int mock, char *err, size_t errlen);

/* Keepalive: after a successful DRIVE the applied speed/steer are stored and a thread resends them
 * through the backend every period_ms (spec: 200 ms). A successful ESTOP or RESET stops the resend;
 * the next successful DRIVE re-arms it. Returns 0 or an errno value. */
int  agentd_keepalive_start(agentd_t *a, unsigned period_ms);
void agentd_keepalive_stop(agentd_t *a);       /* joins the thread; for tests and shutdown */
int  agentd_keepalive_active(agentd_t *a);
/* Stops the resend but keeps the thread (safe while the server runs, unlike _stop); a later DRIVE re-arms. */
void agentd_keepalive_disarm(agentd_t *a, unsigned hold_ms);

#endif
