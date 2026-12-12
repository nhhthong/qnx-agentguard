/* SPDX-License-Identifier: MIT */
/* HTTP/1.1 client for the LLM endpoint (docs/SPEC.md, "LLM client và vòng tool"): POSIX socket,
 * OpenSSL when built with AG_HAVE_TLS (TLS >= 1.2, peer and hostname verified, SNI), one deadline for
 * name lookup + connect + send + receive, Connection: close, Content-Length / chunked / close-delimited replies,
 * body capped at LLM_HTTP_MAX_BODY. It never logs; headers passed in are never echoed back. */
#ifndef AG_LLM_HTTP_H
#define AG_LLM_HTTP_H

#include <stddef.h>

#define LLM_HTTP_MAX_BODY (1024u * 1024u)
#define LLM_HTTP_MAX_HEAD (64u * 1024u)   /* status line + headers, also slack for chunk framing */

typedef enum {
    LLM_OK = 0,
    LLM_ERR_URL,        /* bad base_url or path, or scheme does not match the tls setting */
    LLM_ERR_DNS,
    LLM_ERR_CONNECT,
    LLM_ERR_TLS,        /* handshake or verification failed: no request byte was sent */
    LLM_ERR_SEND,
    LLM_ERR_RECV,
    LLM_ERR_TIMEOUT,    /* the timeout_s deadline passed */
    LLM_ERR_HTTP,       /* the reply is not valid HTTP/1.x */
    LLM_ERR_TOO_LARGE,  /* body over LLM_HTTP_MAX_BODY */
    LLM_ERR_NOMEM
} llm_err_t;

typedef struct {
    const char *base_url;   /* "https://host[:port][/prefix]" or "http://..." */
    int         tls;        /* 1: base_url must be https; 0: base_url must be http */
    const char *ca_file;    /* NULL or "" = OpenSSL default verify paths */
    int         timeout_s;  /* one deadline for lookup + connect + send + receive; <= 0 means 20 */
} llm_http_cfg_t;

typedef struct {
    int       status;       /* HTTP status code; 0 when no reply was parsed */
    char     *body;         /* malloc'd, NUL-terminated (NUL not counted); NULL on error */
    size_t    body_len;
    llm_err_t err;
    int       os_errno;     /* errno behind a connect/send/recv error, else 0 */
    char      msg[160];    /* "" or a short reason, never containing request headers or body */
} llm_http_resp_t;

/* POSTs body to <base_url prefix><path> (path starts with '/'). extra_headers is NULL or complete
 * "Name: value\r\n" lines (T-16 passes Authorization here). Returns 0 when an HTTP reply was read,
 * whatever its status, and -1 with out->err and out->msg set otherwise. Free with llm_http_resp_free. */
int llm_http_post(const llm_http_cfg_t *cfg, const char *path, const char *extra_headers,
                  const char *body, size_t body_len, llm_http_resp_t *out);

void llm_http_resp_free(llm_http_resp_t *r);

/* Tests only: the name lookup llm_http_post runs (getaddrinfo when NULL). It runs in a helper thread so the
 * deadline also covers it; its result is freed with freeaddrinfo. */
struct addrinfo;
extern int (*llm_http_resolve)(const char *host, const char *port, const struct addrinfo *hints,
                               struct addrinfo **res);

/* Tests only: when set, llm_http_post calls it once with the request buffer (headers, which carry the
 * key, and body) right after that buffer was zeroed, which happens as soon as the send ends. */
extern void (*llm_http_after_send)(const char *req, size_t n);

/* State for llm_http_chat. */
typedef struct {
    llm_http_cfg_t cfg;
    const char    *extra_headers;   /* as for llm_http_post; NULL for none */
} llm_http_ctx_t;

/* Same shape as the tool loop's LLM function (llm_fn in mock_llm.h): POSTs request_json to
 * <base_url prefix>/chat/completions; ctx is an llm_http_ctx_t. Returns 0 when an HTTP reply was
 * read, whatever its status: *response_json is the malloc'd body (caller frees), *http_code its
 * status. Otherwise returns an errno-like value (EINVAL url, EHOSTUNREACH dns, the connect errno,
 * EPROTO tls or bad HTTP, EIO send/recv, ETIMEDOUT, EMSGSIZE too large, ENOMEM), leaves
 * *response_json NULL and writes "<kind>: <reason>" to err, kind as llm_err_name. */
int llm_http_chat(void *ctx, const char *request_json, char **response_json,
                  int *http_code, char *err, size_t errlen);

/* "url", "dns", "connect", "tls", "send", "recv", "timeout", "http", "too_large", "nomem" ("" for LLM_OK). */
const char *llm_err_name(llm_err_t e);

/* Exposed for unit tests. */
typedef struct {
    int  https;
    char host[256];
    char port[8];
    char prefix[512];       /* path of base_url without trailing '/', "" when none */
} llm_url_t;

/* Returns 0, or -1 for an unsupported scheme, empty host, bad port, userinfo, query, fragment,
 * whitespace or control characters. */
int llm_url_parse(const char *url, llm_url_t *u);

/* Parses a raw HTTP/1.x reply received so far; eof says the peer closed. Returns 1 when complete
 * (sets *status and a malloc'd NUL-terminated *body of *body_len bytes), 0 when more bytes are needed,
 * or -(llm_err_t): -LLM_ERR_HTTP malformed or truncated, -LLM_ERR_TOO_LARGE, -LLM_ERR_NOMEM. */
int llm_http_parse(const char *raw, size_t len, int eof, int *status, char **body, size_t *body_len);

#endif
