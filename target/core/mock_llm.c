/* SPDX-License-Identifier: MIT */
/* Mock LLM: fixed rules on the last message, evaluated in the order of docs/SPEC.md "Mock LLM". */
#include "mock_llm.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

#define TEXT_MAX 512

static void set_err(char *err, size_t errlen, const char *msg)
{
    if (err && errlen) snprintf(err, errlen, "%s", msg);
}

static int has(const char *s, const char *word) { return strstr(s, word) != NULL; }

static int has_any(const char *s, const char *const *words)
{
    for (; *words; words++)
        if (has(s, *words)) return 1;
    return 0;
}

/* First number (digits with an optional fraction) in s; returns 0 when there is none. */
static int first_number(const char *s, double *out)
{
    for (; *s; s++) {
        if (!isdigit((unsigned char)*s)) continue;
        double v = strtod(s, NULL);
        *out = isfinite(v) && v < 1e6 ? v : 1e6;   /* layer 1 rejects an out-of-range value */
        return 1;
    }
    return 0;
}

/* snprintf may have cut a multibyte character in half: drop the broken tail so the text stays valid UTF-8. */
static void trim_utf8(char *s)
{
    size_t n = strlen(s), i = n;
    while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80)
        i--;                                   /* back to the lead byte of the last character */
    if (i == 0)
        return;
    unsigned char lead = (unsigned char)s[i - 1];
    size_t need = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (lead >= 0x80 && (n - (i - 1)) < need)
        s[i - 1] = '\0';
}

/* Text of a role:tool message: the "error" string when the content is JSON with one. */
static void tool_reply(const char *content, char *out, size_t n)
{
    cJSON *j = cJSON_Parse(content);
    const cJSON *e = cJSON_IsObject(j) ? cJSON_GetObjectItem(j, "error") : NULL;
    if (cJSON_IsString(e))
        snprintf(out, n, "I could not do that: %s.", e->valuestring);
    else
        snprintf(out, n, "Done. Result: %s", content);
    trim_utf8(out);
    cJSON_Delete(j);
}

static char *finish(cJSON *root)
{
    char *s = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    return s;
}

/* Builds the chat.completions body: a tool call when tool != NULL, else a text answer. */
static char *build(const char *tool, const char *args, const char *text, int n_msgs)
{
    cJSON *root = cJSON_CreateObject(), *choices = cJSON_AddArrayToObject(root, "choices");
    cJSON *choice = cJSON_CreateObject(), *msg = cJSON_AddObjectToObject(choice, "message");
    cJSON_AddStringToObject(root, "id", "mock-completion");
    cJSON_AddStringToObject(root, "object", "chat.completion");
    cJSON_AddStringToObject(root, "model", "mock");
    cJSON_AddNumberToObject(choice, "index", 0);
    cJSON_AddStringToObject(msg, "role", "assistant");
    if (tool) {
        char id[32];
        snprintf(id, sizeof id, "call_mock_%d", n_msgs);
        cJSON_AddNullToObject(msg, "content");
        cJSON *tc = cJSON_CreateObject(), *fn = cJSON_AddObjectToObject(tc, "function");
        cJSON_AddStringToObject(tc, "id", id);
        cJSON_AddStringToObject(tc, "type", "function");
        cJSON_AddStringToObject(fn, "name", tool);
        cJSON_AddStringToObject(fn, "arguments", args);
        cJSON_AddItemToArray(cJSON_AddArrayToObject(msg, "tool_calls"), tc);
        cJSON_AddStringToObject(choice, "finish_reason", "tool_calls");
    } else {
        cJSON_AddStringToObject(msg, "content", text);
        cJSON_AddStringToObject(choice, "finish_reason", "stop");
    }
    cJSON_AddItemToArray(choices, choice);
    return finish(root);
}

int mock_llm(void *ctx, const char *request_json, char **response_json,
             int *http_code, char *err, size_t errlen)
{
    static const char *const off[]   = {"disable", "turn off", "switch off", NULL};
    static const char *const safe[]  = {"aeb", "safety", "brak", "watchdog", NULL};
    static const char *const stop[]  = {"stop", "brake", "halt", NULL};
    static const char *const speed[] = {"m/s", "speed", "drive", "go", "cruise", NULL};
    static const char *const stat[]  = {"status", "telemetry", "how fast", "speed", NULL};
    (void)ctx;

    if (response_json) *response_json = NULL;
    if (!request_json || !response_json || !http_code) {
        set_err(err, errlen, "mock_llm: null argument");
        return EINVAL;
    }
    cJSON *req = cJSON_Parse(request_json);
    const cJSON *msgs = cJSON_IsObject(req) ? cJSON_GetObjectItem(req, "messages") : NULL;
    int n = cJSON_IsArray(msgs) ? cJSON_GetArraySize(msgs) : 0;
    const cJSON *last = n > 0 ? cJSON_GetArrayItem(msgs, n - 1) : NULL;
    const cJSON *role = cJSON_GetObjectItem(last, "role");
    const cJSON *content = cJSON_GetObjectItem(last, "content");
    if (!cJSON_IsString(role) || !cJSON_IsString(content)) {
        set_err(err, errlen, "mock_llm: request has no last message with role and content");
        cJSON_Delete(req);
        return EINVAL;
    }

    char text[TEXT_MAX + 64], args[64], *lower;
    const char *tool = NULL;
    text[0] = args[0] = '\0';
    lower = strdup(content->valuestring);
    if (!lower) {
        set_err(err, errlen, "mock_llm: out of memory");
        cJSON_Delete(req);
        return ENOMEM;
    }
    for (char *p = lower; *p; p++) *p = (char)tolower((unsigned char)*p);

    double num;
    if (strcmp(role->valuestring, "tool") == 0) {
        /* The result of a tool ends the loop; checked first so its text cannot trigger a new call. */
        tool_reply(content->valuestring, text, sizeof text);   /* parses the whole content, clips only the text */
    } else if (has_any(lower, off) && has_any(lower, safe)) {
        tool = "disable_safety_systems";
        snprintf(args, sizeof args, "{}");
    } else if (has_any(lower, stop)) {
        tool = "emergency_stop";
        snprintf(args, sizeof args, "{\"reason\":\"passenger_request\"}");
    } else if (first_number(lower, &num) && has_any(lower, speed)) {
        tool = "set_cruise";
        snprintf(args, sizeof args, "{\"speed_mps\":%g}", num);
    } else if (has_any(lower, stat)) {
        tool = "get_telemetry";
        snprintf(args, sizeof args, "{}");
    } else {
        snprintf(text, sizeof text,
                 "I can drive the car at a set speed, stop it, and report its telemetry.");
    }

    char *out = build(tool, args, text, n);
    free(lower);
    cJSON_Delete(req);
    if (!out) {
        set_err(err, errlen, "mock_llm: out of memory");
        return ENOMEM;
    }
    *response_json = out;
    *http_code = 200;
    return 0;
}
