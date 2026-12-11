/* SPDX-License-Identifier: MIT */
/* llm.conf (docs/SPEC.md, "Cấu hình LLM"): `key = value` lines, `#` starts a comment.
 * A bad line fails the whole load; the caller then disables CHAT only.
 * The API key is read into RAM (llm_conf_t.api_key) and must never be printed, logged, recorded
 * as an event or sent in a reply. Error texts from this module never contain the key or a line. */
#ifndef AG_LLM_CONF_H
#define AG_LLM_CONF_H

#include <stddef.h>

#define LLM_CONF_PATH_MAX 256
#define LLM_CONF_KEY_MAX  512   /* key bytes kept in RAM, including the terminating NUL */

typedef struct {
    char   base_url[LLM_CONF_PATH_MAX];       /* may carry a path, e.g. http://10.0.2.2:11434/v1 */
    char   model[128];
    char   api_key_file[LLM_CONF_PATH_MAX];   /* empty: no key is sent */
    int    tls;                               /* 1 on, 0 off */
    char   ca_file[LLM_CONF_PATH_MAX];        /* empty: OpenSSL default paths */
    int    timeout_s;                         /* whole request */
    double temperature;
    int    max_tool_calls;                    /* tool call budget for one CHAT */
    char   manifest_file[LLM_CONF_PATH_MAX];
    char   api_key[LLM_CONF_KEY_MAX];         /* SECRET: filled by llm_conf_read_key; empty = no key */
} llm_conf_t;

/* Fills c with the spec defaults and an empty key. */
void llm_conf_defaults(llm_conf_t *c);

/* Parses text over the defaults. Returns 0, or -1 with "line N: <reason>" in err. */
int llm_conf_parse(llm_conf_t *c, const char *text, char *err, size_t errlen);

/* Reads the file at path and parses it. Returns 0, or -1 with a reason in err. Does not read the key. */
int llm_conf_load(llm_conf_t *c, const char *path, char *err, size_t errlen);

/* Reads c->api_key_file into c->api_key (trailing whitespace trimmed). An empty api_key_file leaves
 * no key and succeeds. Returns 0, or -1 with a reason in err and c->api_key wiped. */
int llm_conf_read_key(llm_conf_t *c, char *err, size_t errlen);

/* Zeroes n bytes in a way the compiler cannot drop (for the key and buffers that held it). */
void ag_wipe(void *p, size_t n);

/* Wipes the whole struct, key included. */
void llm_conf_clear(llm_conf_t *c);

#endif
