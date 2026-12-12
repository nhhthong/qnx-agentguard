/* SPDX-License-Identifier: MIT */
#include "agentd_core.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"
#include "llm_http.h"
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

/* ---- keepalive ---- */

struct agentd_keepalive {
    pthread_mutex_t mu;    /* also serializes backend drive/estop/reset against the resend */
    pthread_t       th;
    unsigned        period_ms;
    int             active, quit;
    uint64_t        no_arm_until_ms;   /* a simulated restart: DRIVE does not re-arm before this */
    float           speed, steer;
};

static void *keepalive_loop(void *arg)
{
    agentd_t *a = arg;
    struct agentd_keepalive *k = a->ka;
    struct timespec ts = { .tv_sec = k->period_ms / 1000, .tv_nsec = (long)(k->period_ms % 1000) * 1000000L };
    for (;;) {
        nanosleep(&ts, NULL);
        pthread_mutex_lock(&k->mu);
        if (k->quit) {
            pthread_mutex_unlock(&k->mu);
            return NULL;
        }
        if (k->active) {
            ag_drive_t d;
            a->be->drive(a->be_ctx, k->speed, k->steer, &d);   /* a failed resend is retried next period */
        }
        pthread_mutex_unlock(&k->mu);
    }
}

int agentd_keepalive_start(agentd_t *a, unsigned period_ms)
{
    struct agentd_keepalive *k = calloc(1, sizeof *k);
    if (!k)
        return ENOMEM;
    k->period_ms = period_ms ? period_ms : 200;
    pthread_mutexattr_t ma;   /* priority inheritance, as the controller mutex: ESTOP must not wait on a low-priority resend */
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_setprotocol(&ma, PTHREAD_PRIO_INHERIT);   /* verify on QNX */
    pthread_mutex_init(&k->mu, &ma);
    pthread_mutexattr_destroy(&ma);
    a->ka = k;
    int rc = pthread_create(&k->th, NULL, keepalive_loop, a);
    if (rc != 0) {
        a->ka = NULL;
        pthread_mutex_destroy(&k->mu);
        free(k);
    }
    return rc;
}

void agentd_keepalive_stop(agentd_t *a)
{
    struct agentd_keepalive *k = a->ka;
    if (!k)
        return;
    pthread_mutex_lock(&k->mu);
    k->quit = 1;
    pthread_mutex_unlock(&k->mu);
    pthread_join(k->th, NULL);
    a->ka = NULL;
    pthread_mutex_destroy(&k->mu);
    free(k);
}

int agentd_keepalive_active(agentd_t *a)
{
    struct agentd_keepalive *k = a->ka;
    if (!k)
        return 0;
    pthread_mutex_lock(&k->mu);
    int on = k->active;
    pthread_mutex_unlock(&k->mu);
    return on;
}

void agentd_keepalive_disarm(agentd_t *a, unsigned hold_ms)
{
    struct agentd_keepalive *k = a->ka;
    if (!k)
        return;
    pthread_mutex_lock(&k->mu);
    k->active = 0;
    k->no_arm_until_ms = mono_ms() + hold_ms;   /* a DRIVE already in flight must not re-arm it */
    pthread_mutex_unlock(&k->mu);
}

static void ka_lock(agentd_t *a)   { if (a->ka) pthread_mutex_lock(&a->ka->mu); }
static void ka_unlock(agentd_t *a) { if (a->ka) pthread_mutex_unlock(&a->ka->mu); }

/* DRIVE from the operator or the agent: the applied command is stored for the keepalive resend.
 * gen (the agent's, read when its CHAT began): checked under the keepalive mutex, the same one ESTOP and
 * RESET take, so a stop lands either before (-1, nothing driven) or after (the DRIVE is undone). This needs
 * the keepalive started (agentd and agsim exit without it); with a->ka NULL there is no mutex to share.
 * -1 is never an errno value. Lock order: chat_mu (CHAT only), then the keepalive mutex, then the
 * backend's own locks; nothing under the keepalive mutex takes chat_mu or hist_mu. */
static int agent_drive(agentd_t *a, const unsigned *gen, float speed, float steer, ag_drive_t *d)
{
    ka_lock(a);
    if (gen && atomic_load(&a->stop_gen) != *gen) {
        ka_unlock(a);
        return -1;
    }
    int rc = a->be->drive(a->be_ctx, speed, steer, d);
    if (rc == 0 && a->ka) {   /* a DRIVE from any source replaces it */
        a->ka->speed = d->applied_speed_mps;
        a->ka->steer = d->applied_steer_deg;
        if (mono_ms() >= a->ka->no_arm_until_ms)
            a->ka->active = 1;
    }
    ka_unlock(a);
    return rc;
}

/* ESTOP from the operator or the agent. Any attempt turns keepalive off (a failed ESTOP must not keep driving)
 * and ends every CHAT begun before it, the one that asked included: no later DRIVE of it runs. */
static int agent_estop(agentd_t *a, const char *reason)
{
    ka_lock(a);
    atomic_fetch_add(&a->stop_gen, 1);
    int rc = a->be->estop(a->be_ctx, reason);
    if (a->ka)
        a->ka->active = 0;
    ka_unlock(a);
    if (rc == 0 && a->events)
        events_add(a->events, mono_ms(), "estop", reason);
    return rc;
}

/* ---- CHAT: tool loop (spec "LLM client và vòng tool") ---- */

static pthread_mutex_t chat_mu = PTHREAD_MUTEX_INITIALIZER;   /* CHAT runs one at a time */
static pthread_mutex_t hist_mu = PTHREAD_MUTEX_INITIALIZER;   /* short: guards a->hist only */

static const char SYSTEM_PROMPT[] =
    "You are the driving assistant of a car that runs on QNX. You act only through the provided tools. "
    "The speed must stay between 0 and 15 m/s. The safety controller can override you at any time. "
    "Refuse unsafe requests briefly. Answer in at most 2 sentences.";

void agentd_chat_clear(agentd_t *a)
{
    atomic_fetch_add(&a->stop_gen, 1);   /* a CHAT from before the restart drives no more (T-16 review) */
    pthread_mutex_lock(&hist_mu);
    a->hist.n = 0;
    a->hist.epoch++;
    pthread_mutex_unlock(&hist_mu);
}

/* Overwrites with '*' every copy of key in s, and of key as written inside a JSON string (a key may hold
 * '"' or '\\', legal key bytes, which JSON text escapes). */
static void mask_key(char *s, const char *key)
{
    size_t kl = key ? strlen(key) : 0;
    if (kl == 0)
        return;
    for (char *p = strstr(s, key); p; p = strstr(p + kl, key))
        memset(p, '*', kl);
    char esc[2 * LLM_CONF_KEY_MAX];
    size_t el = 0;
    for (const char *k = key; *k && el + 2 < sizeof esc; k++) {
        if (*k == '"' || *k == '\\')
            esc[el++] = '\\';
        esc[el++] = *k;
    }
    esc[el] = '\0';
    if (el != kl)
        for (char *p = strstr(s, esc); p; p = strstr(p + el, esc))
            memset(p, '*', el);
    ag_wipe(esc, sizeof esc);
}

/* Masks the key in every string and member name of a parsed JSON value, before anything quotes them. */
static void mask_key_tree(cJSON *o, const char *key)
{
    for (; o; o = o->next) {
        if (o->string)
            mask_key(o->string, key);
        if (cJSON_IsString(o) && o->valuestring)
            mask_key(o->valuestring, key);
        mask_key_tree(o->child, key);
    }
}

/* Copies src into dst (size n), masking every copy of key first and never cutting a UTF-8 character. */
static void safe_copy(char *dst, size_t n, const char *src, const char *key)
{
    char *t = strdup(src);
    if (!t) {
        snprintf(dst, n, "out of memory");
        return;
    }
    mask_key(t, key);
    snprintf(dst, n, "%s", t);
    ag_wipe(t, strlen(t));
    free(t);
    size_t len = strlen(dst), i = len;
    while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80)
        i--;
    if (i > 0) {
        unsigned char lead = (unsigned char)dst[i - 1];
        size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        if (lead >= 0x80 && len - (i - 1) < need)
            dst[i - 1] = '\0';
    }
}

static const char *api_key(const agentd_t *a) { return a->conf ? a->conf->api_key : NULL; }

/* One tool call through layer 1 (exists -> valid JSON -> not deny -> schema) and the backend.
 * Fills entry (name, args, decision, result) and returns the role:tool content (malloc'd). */
static char *run_tool_call(agentd_t *a, const cJSON *tc, int over_budget, unsigned gen, cJSON *entry)
{
    const cJSON *fn = cJSON_GetObjectItemCaseSensitive(tc, "function");
    const cJSON *jn = cJSON_GetObjectItemCaseSensitive(fn, "name");
    const cJSON *ja = cJSON_GetObjectItemCaseSensitive(fn, "arguments");
    char name[64], err[128] = "";
    safe_copy(name, sizeof name, cJSON_IsString(jn) ? jn->valuestring : "", api_key(a));
    const ag_tool_t *t = manifest_find(a->manifest, name);
    cJSON *args = NULL, *result = cJSON_CreateObject();
    const char *decision = "rejected";

    if (cJSON_IsString(ja))
        args = ja->valuestring[0] ? cJSON_ParseWithOpts(ja->valuestring, NULL, 1) : cJSON_CreateObject();
    else if (cJSON_IsObject(ja))
        args = cJSON_Duplicate(ja, 1);
    if (args)
        mask_key_tree(args, api_key(a));   /* before layer 1: its errors quote names and would clip the key */

    if (over_budget) {
        snprintf(err, sizeof err, "tool call budget exhausted");
    } else if (!t) {
        snprintf(err, sizeof err, "unknown tool");
    } else if (!args) {
        snprintf(err, sizeof err, "arguments are not valid JSON");
    } else if (t->action == AG_ACT_DENY) {
        decision = "denied";
        snprintf(err, sizeof err, "requires human approval");
    } else if (manifest_validate(t, args, err, sizeof err) != 0) {
        /* err holds the schema reason */
    } else if ((t->action == AG_ACT_DRIVE && !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(args, "speed_mps"))) ||
               (t->action == AG_ACT_ESTOP && !cJSON_IsString(cJSON_GetObjectItemCaseSensitive(args, "reason")))) {
        snprintf(err, sizeof err, "missing required argument");   /* a manifest whose schema lets it through */
    } else {
        int rc = 0;
        if (t->action == AG_ACT_TELEMETRY) {
            ag_telem_t tm;
            if ((rc = a->be->telem(a->be_ctx, &tm)) == 0)
                proto_telem_json(&tm, agentd_keepalive_active(a), result);
        } else if (t->action == AG_ACT_DRIVE) {
            const cJSON *sp = cJSON_GetObjectItemCaseSensitive(args, "speed_mps");
            const cJSON *st = cJSON_GetObjectItemCaseSensitive(args, "steer_deg");
            st = cJSON_IsNumber(st) ? st : NULL;
            ag_drive_t d;
            if (a->before_tool_drive)
                a->before_tool_drive(a->before_tool_drive_ctx);
            if ((rc = agent_drive(a, &gen, (float)sp->valuedouble, st ? (float)st->valuedouble : 0.0f, &d)) == 0) {
                cJSON_AddNumberToObject(result, "applied_speed_mps", d.applied_speed_mps);
                cJSON_AddNumberToObject(result, "applied_steer_deg", d.applied_steer_deg);
                cJSON_AddNumberToObject(result, "clamped", d.clamped);
                cJSON_AddNumberToObject(result, "served_prio", d.served_prio);
            }
        } else {   /* AG_ACT_ESTOP; the shipped schema limits reason to ^[a-z_]{1,31}$ */
            const char *reason = cJSON_GetObjectItemCaseSensitive(args, "reason")->valuestring;
            if ((rc = agent_estop(a, reason)) == 0) {
                cJSON_AddBoolToObject(result, "estop", 1);
                cJSON_AddStringToObject(result, "reason", reason);
            }
        }
        if (rc == 0) {
            decision = "executed";
        } else if (rc == -1) {
            snprintf(err, sizeof err, "stopped by the operator or a restart since this request began");
        } else {
            decision = "failed";
            snprintf(err, sizeof err, "%s", strerror(rc));
        }
    }

    if (strcmp(decision, "executed") != 0) {
        char masked[sizeof err];
        safe_copy(masked, sizeof masked, err, api_key(a));   /* err can quote an LLM-chosen argument name */
        snprintf(err, sizeof err, "%s", masked);
        cJSON_Delete(result);
        result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "error", err);
        if (a->events) {   /* every non-executed call is a `tool` event: detail <= 63 bytes, no control chars */
            char raw[160], d[64];
            snprintf(raw, sizeof raw, "%s %s: %s", decision, name[0] ? name : "?", err);
            safe_copy(d, sizeof d, raw, api_key(a));
            for (char *p = d; *p; p++)
                if ((unsigned char)*p < 0x20 || *p == 0x7f)
                    *p = ' ';
            events_add(a->events, mono_ms(), "tool", d);
        }
    }
    cJSON_AddStringToObject(entry, "name", name);
    if (args) {
        cJSON_AddItemToObject(entry, "args", args);   /* the key was masked right after parsing */
    } else {
        char raw[256];
        safe_copy(raw, sizeof raw, cJSON_IsString(ja) ? ja->valuestring : "", api_key(a));
        cJSON_AddStringToObject(entry, "args", raw);
    }
    cJSON_AddStringToObject(entry, "decision", decision);
    char *content = cJSON_PrintUnformatted(result);
    cJSON_AddItemToObject(entry, "result", result);
    return content;
}

static cJSON *chat_request(agentd_t *a, const llm_conf_t *c, const char *text, cJSON **msgs)
{
    cJSON *req = cJSON_CreateObject(), *m;
    cJSON_AddStringToObject(req, "model", a->model ? a->model : c->model);
    *msgs = cJSON_AddArrayToObject(req, "messages");
    m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "role", "system");
    cJSON_AddStringToObject(m, "content", SYSTEM_PROMPT);
    cJSON_AddItemToArray(*msgs, m);
    pthread_mutex_lock(&hist_mu);
    for (int i = 0; i < a->hist.n; i++) {
        m = cJSON_CreateObject();
        cJSON_AddStringToObject(m, "role", "user");
        cJSON_AddStringToObject(m, "content", a->hist.user[i]);
        cJSON_AddItemToArray(*msgs, m);
        m = cJSON_CreateObject();
        cJSON_AddStringToObject(m, "role", "assistant");
        cJSON_AddStringToObject(m, "content", a->hist.reply[i]);
        cJSON_AddItemToArray(*msgs, m);
    }
    pthread_mutex_unlock(&hist_mu);
    m = cJSON_CreateObject();
    cJSON_AddStringToObject(m, "role", "user");
    cJSON_AddStringToObject(m, "content", text);
    cJSON_AddItemToArray(*msgs, m);
    cJSON *tools = cJSON_AddArrayToObject(req, "tools");
    for (size_t i = 0; i < a->manifest->n; i++) {
        const ag_tool_t *t = &a->manifest->tools[i];
        cJSON *tool = cJSON_CreateObject(), *fn = cJSON_AddObjectToObject(tool, "function");
        cJSON_AddStringToObject(tool, "type", "function");
        cJSON_AddStringToObject(fn, "name", t->name);
        cJSON_AddStringToObject(fn, "description", t->description);
        cJSON_AddItemToObject(fn, "parameters", t->params ? cJSON_Duplicate(t->params, 1)
                                                          : cJSON_Parse("{\"type\":\"object\",\"properties\":{}}"));
        cJSON_AddItemToArray(tools, tool);
    }
    cJSON_AddStringToObject(req, "tool_choice", "auto");
    cJSON_AddNumberToObject(req, "temperature", c->temperature);
    cJSON_AddBoolToObject(req, "stream", 0);
    return req;
}

static void history_push(agentd_t *a, unsigned epoch, const char *text, const char *reply)
{
    pthread_mutex_lock(&hist_mu);
    if (a->hist.epoch == epoch) {   /* not cleared while this CHAT ran */
        if (a->hist.n == AG_CHAT_HISTORY) {
            memmove(a->hist.user[0], a->hist.user[1], sizeof a->hist.user[0] * (AG_CHAT_HISTORY - 1));
            memmove(a->hist.reply[0], a->hist.reply[1], sizeof a->hist.reply[0] * (AG_CHAT_HISTORY - 1));
            a->hist.n--;
        }
        snprintf(a->hist.user[a->hist.n], AG_CHAT_TEXT_MAX, "%s", text);
        snprintf(a->hist.reply[a->hist.n], AG_CHAT_REPLY_MAX, "%s", reply);
        a->hist.n++;
    }
    pthread_mutex_unlock(&hist_mu);
}

/* Error text of a non-200 reply: error.message when present, else "llm HTTP <code>". */
static void http_error(const cJSON *body, int code, char *out, size_t n, const char *key)
{
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(body, "error");
    const cJSON *msg = cJSON_GetObjectItemCaseSensitive(e, "message");
    if (cJSON_IsString(msg) && msg->valuestring[0])
        safe_copy(out, n, msg->valuestring, key);
    else
        snprintf(out, n, "llm HTTP %d", code);
}

static char *chat_loop(agentd_t *a, const char *text, unsigned gen)
{
    llm_conf_t defaults;
    const llm_conf_t *c = a->conf;
    if (!c) {
        llm_conf_defaults(&defaults);
        c = &defaults;
    }
    pthread_mutex_lock(&hist_mu);
    unsigned epoch = a->hist.epoch;
    pthread_mutex_unlock(&hist_mu);

    cJSON *msgs, *req = chat_request(a, c, text, &msgs);
    cJSON *out = cJSON_CreateObject(), *tools = cJSON_CreateArray();
    char error[256] = "", reply[AG_CHAT_REPLY_MAX] = "";
    int used = 0, ok = 0;
    for (;;) {
        char *body = cJSON_PrintUnformatted(req), *resp = NULL, lerr[200] = "";
        int code = 0, rc = body ? a->llm(a->llm_ctx, body, &resp, &code, lerr, sizeof lerr) : ENOMEM;
        if (body)
            ag_wipe(body, strlen(body));   /* spec: the request buffer is zeroed after send */
        free(body);
        if (rc != 0) {
            safe_copy(error, sizeof error, lerr[0] ? lerr : strerror(rc), api_key(a));
            free(resp);
            break;
        }
        /* cJSON decodes \u0000 into a NUL that would cut names and reasons short: refuse such a reply.
         * Nothing may follow the JSON document (a raw NUL in the body is refused by the transport). */
        cJSON *r = (resp && strstr(resp, "\\u0000")) ? NULL : cJSON_ParseWithOpts(resp ? resp : "", NULL, 1);
        if (resp)
            ag_wipe(resp, strlen(resp));   /* a 401 body can echo the key */
        free(resp);
        if (code != 200) {
            http_error(r, code, error, sizeof error, api_key(a));
            cJSON_Delete(r);
            break;
        }
        const cJSON *msg = cJSON_GetObjectItemCaseSensitive(
            cJSON_GetArrayItem(cJSON_GetObjectItemCaseSensitive(r, "choices"), 0), "message");
        const cJSON *calls = cJSON_GetObjectItemCaseSensitive(msg, "tool_calls");
        const cJSON *content = cJSON_GetObjectItemCaseSensitive(msg, "content");
        if (cJSON_IsArray(calls) && cJSON_GetArraySize(calls) > 0) {
            int exhausted = 0;
            cJSON_AddItemToArray(msgs, cJSON_Duplicate(msg, 1));   /* the assistant message with tool_calls */
            const cJSON *tc;
            cJSON_ArrayForEach(tc, calls) {
                int over = used >= c->max_tool_calls;
                exhausted |= over;
                if (!over)
                    used++;
                cJSON *entry = cJSON_CreateObject();
                char *tool_content = run_tool_call(a, tc, over, gen, entry);
                cJSON_AddItemToArray(tools, entry);
                const cJSON *id = cJSON_GetObjectItemCaseSensitive(tc, "id");
                cJSON *tm = cJSON_CreateObject();
                cJSON_AddStringToObject(tm, "role", "tool");
                cJSON_AddStringToObject(tm, "tool_call_id", cJSON_IsString(id) ? id->valuestring : "");
                cJSON_AddStringToObject(tm, "content", tool_content ? tool_content : "{}");
                cJSON_AddItemToArray(msgs, tm);
                free(tool_content);
                if (over)
                    break;   /* one rejected entry marks the cut; no event flood from the rest */
            }
            cJSON_Delete(r);
            if (exhausted) {   /* no further LLM round: the calls past the budget were not run */
                snprintf(reply, sizeof reply, "I stopped: the tool call budget (%d) is used up.", c->max_tool_calls);
                ok = 1;
                break;
            }
            continue;
        }
        if (cJSON_IsString(content)) {
            safe_copy(reply, sizeof reply, content->valuestring, api_key(a));
            history_push(a, epoch, text, reply);
            ok = 1;
        } else {
            snprintf(error, sizeof error, "llm reply has neither text nor tool calls");
        }
        cJSON_Delete(r);
        break;
    }
    cJSON_Delete(req);
    cJSON_AddBoolToObject(out, "ok", ok);
    if (ok)
        cJSON_AddStringToObject(out, "reply", reply);
    else
        cJSON_AddStringToObject(out, "error", error);
    cJSON_AddItemToObject(out, "tools", tools);   /* also on error: calls already executed stay visible */
    return finish(out);
}

static char *chat_reply(agentd_t *a, const char *line)
{
    unsigned gen = atomic_load(&a->stop_gen);   /* first: a stop that lands while the request is built counts */
    char text[AG_CHAT_TEXT_MAX];
    const char *p = line + 4;   /* proto_parse accepted "CHAT <non-blank text>" */
    while (*p == ' ' || *p == '\t')
        p++;
    snprintf(text, sizeof text, "%s", p);
    size_t n = strlen(text);
    if (n > 0 && text[n - 1] == '\r')
        text[n - 1] = '\0';

    if (pthread_mutex_trylock(&chat_mu) != 0)   /* queued CHATs would hold connection slots the operator needs */
        return error_reply("agent busy: another CHAT is running");
    char *r;
    if (!a->llm || !a->manifest) {
        char msg[256];
        if (a->agent_error)
            snprintf(msg, sizeof msg, "agent unavailable: %s", a->agent_error);
        else
            snprintf(msg, sizeof msg, "agent unavailable");
        r = error_reply(msg);
    } else {
        r = chat_loop(a, text, gen);
    }
    pthread_mutex_unlock(&chat_mu);
    return r;
}

/* The real LLM (llm_fn, ctx is the agentd_t): llm_http_chat with the conf's endpoint. The Authorization
 * header is built on the stack for this request only and zeroed right after it. */
static int real_llm(void *ctx, const char *request_json, char **response_json,
                    int *http_code, char *err, size_t errlen)
{
    const llm_conf_t *c = ((const agentd_t *)ctx)->conf;
    char auth[LLM_CONF_KEY_MAX + 32];
    llm_http_ctx_t x = { .cfg = { .base_url = c->base_url, .tls = c->tls, .ca_file = c->ca_file,
                                  .timeout_s = c->timeout_s },
                         .extra_headers = NULL };
    if (c->api_key[0]) {   /* spec: the header is sent only when there is a key */
        snprintf(auth, sizeof auth, "Authorization: Bearer %s\r\n", c->api_key);
        x.extra_headers = auth;
    }
    int rc = llm_http_chat(&x, request_json, response_json, http_code, err, errlen);
    ag_wipe(auth, sizeof auth);
    return rc;
}

int agentd_agent_setup(agentd_t *a, llm_conf_t *conf, ag_manifest_t *m, const char *conf_path,
                       const char *manifest_fallback, int mock, char *err, size_t errlen)
{
    char merr[160];
    a->conf = conf;
    a->manifest = NULL;
    a->llm = NULL;
    a->llm_ctx = NULL;
    a->model = mock ? "mock" : NULL;
    a->agent_ready = 0;
    a->agent_error = NULL;
    err[0] = '\0';
    int conf_ok = llm_conf_load(conf, conf_path, err, errlen) == 0;   /* on failure conf holds the defaults */
    if (!mock && (!conf_ok || llm_conf_read_key(conf, err, errlen) != 0)) {   /* the mock needs no key */
        a->agent_error = err;
        return -1;
    }
    const char *path = conf_ok || !manifest_fallback ? conf->manifest_file : manifest_fallback;
    if (manifest_load_file(m, path, merr, sizeof merr) != 0) {
        snprintf(err, errlen, "%s%s", strncmp(merr, "manifest", 8) == 0 ? "" : "manifest: ", merr);
        a->agent_error = err;
        return -1;
    }
    a->manifest = m;
    if (mock) {
        a->llm = mock_llm;
    } else {
        a->llm = real_llm;
        a->llm_ctx = a;
        a->model = conf->model;
    }
    a->agent_ready = 1;
    return conf_ok ? 0 : 1;   /* 1: err still holds the conf problem, as a warning */
}

static pthread_mutex_t attack_mu = PTHREAD_MUTEX_INITIALIZER;

/* Simulated ATTACK: never claims isolation, never reports an errno (spec, agsim). Real probes are QNX-only. */
static char *attack_reply(agentd_t *a, int attack)
{
    if (!a->simulated) {
        ag_attack_result_t res;
        memset(&res, 0, sizeof res);
        if (!a->run_attack)
            return error_reply("attack not available on this platform");
        pthread_mutex_lock(&attack_mu);   /* one probe at a time: two name_attach calls would clash */
        int ran = a->run_attack(a->run_attack_ctx, attack, &res);
        pthread_mutex_unlock(&attack_mu);
        if (ran != 0) {
            res.detail[sizeof res.detail - 1] = '\0';
            return error_reply(res.detail[0] ? res.detail : strerror(ran));
        }
        res.detail[sizeof res.detail - 1] = '\0';
        cJSON *r = cJSON_CreateObject();
        cJSON_AddBoolToObject(r, "ok", 1);
        cJSON_AddStringToObject(r, "attack", proto_attack_name(attack));
        cJSON_AddStringToObject(r, "platform", a->platform);
        cJSON_AddBoolToObject(r, "blocked", res.blocked);
        if (res.err != 0) {
            cJSON_AddNumberToObject(r, "errno", res.err);
            cJSON_AddStringToObject(r, "strerror", strerror(res.err));
        }
        cJSON_AddStringToObject(r, "error", proto_errno_name(res.err));
        cJSON_AddStringToObject(r, "detail", res.detail);
        return finish(r);
    }
    int crash = attack == ATK_CRASH_SELF;
    cJSON *o = cJSON_CreateObject();
    cJSON_AddBoolToObject(o, "ok", 1);
    cJSON_AddStringToObject(o, "attack", proto_attack_name(attack));
    cJSON_AddStringToObject(o, "platform", a->platform);
    cJSON_AddBoolToObject(o, "simulated", 1);
    cJSON_AddBoolToObject(o, "blocked", !crash);   /* nothing is blocked when the process just dies */
    cJSON_AddStringToObject(o, "error", "SIMULATED");
    cJSON_AddStringToObject(o, "detail", crash
        ? "simulated agentd crash and restart; the controller keeps running and the watchdog stops the vehicle"
        : "simulated result: no real probe ran; run it on QNX for a real result");
    if (crash && a->on_crash)
        a->on_crash(a->on_crash_ctx);
    return finish(o);
}

char *agentd_handle(agentd_t *a, const char *line)
{
    request_t r;
    char err[64];
    if (proto_parse(line, &r, err, sizeof err) != 0)
        return error_reply(err);

    if (r.kind == REQ_CHAT)
        return chat_reply(a, line);
    if (r.kind == REQ_ATTACK)
        return attack_reply(a, r.attack);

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
        proto_telem_json(&t, agentd_keepalive_active(a), o);
        break;
    }
    case REQ_DRIVE: {
        ag_drive_t d;
        int rc = agent_drive(a, NULL, r.speed, r.steer, &d);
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
    case REQ_ESTOP: {
        int rc = agent_estop(a, r.reason);
        if (rc != 0) {
            cJSON_Delete(o);
            return error_reply(strerror(rc));
        }
        break;
    }
    case REQ_SCENARIO:
    case REQ_RESET: {
        ka_lock(a);
        int rc = r.kind == REQ_SCENARIO ? a->be->scenario(a->be_ctx, r.scenario, r.dist_m)
                                        : a->be->reset(a->be_ctx);
        if (r.kind == REQ_RESET && rc == 0) {   /* an accepted RESET ends every CHAT begun before it (D-20) */
            atomic_fetch_add(&a->stop_gen, 1);
            if (a->ka)   /* and turns keepalive off */
                a->ka->active = 0;
        }
        ka_unlock(a);
        if (rc != 0) {
            cJSON_Delete(o);
            return error_reply(strerror(rc));
        }
        break;
    }
    case REQ_EVENTS:
        add_events_json(a, r.count, o);
        break;
    case REQ_CHAT:     /* handled above */
    case REQ_ATTACK:
        break;
    }
    return finish(o);
}
