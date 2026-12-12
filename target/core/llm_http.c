/* SPDX-License-Identifier: MIT */
#include "llm_http.h"

#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <poll.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifdef AG_HAVE_TLS
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>
#endif

#ifndef MSG_NOSIGNAL
/* verify on QNX: MSG_NOSIGNAL */
#define MSG_NOSIGNAL 0   /* agentd ignores SIGPIPE; the probe does too */
#endif

const char *llm_err_name(llm_err_t e)
{
    static const char *const names[] = { "", "url", "dns", "connect", "tls", "send", "recv",
                                         "timeout", "http", "too_large", "nomem" };
    return (unsigned)e < sizeof names / sizeof names[0] ? names[e] : "unknown";
}

/* ---- URL ---------------------------------------------------------------------------------- */

int llm_url_parse(const char *url, llm_url_t *u)
{
    if (!url || !u)
        return -1;
    memset(u, 0, sizeof *u);
    for (const char *c = url; *c; c++)
        if ((unsigned char)*c <= ' ' || *c == 0x7f || *c == '?' || *c == '#' || *c == '@')
            return -1;
    const char *p;
    if (strncasecmp(url, "https://", 8) == 0) {
        u->https = 1;
        p = url + 8;
    } else if (strncasecmp(url, "http://", 7) == 0) {
        p = url + 7;
    } else {
        return -1;
    }
    size_t hl = strcspn(p, ":/");
    if (hl == 0 || hl >= sizeof u->host)
        return -1;
    memcpy(u->host, p, hl);
    p += hl;
    if (*p == ':') {
        p++;
        size_t pl = strspn(p, "0123456789");
        if (pl == 0 || pl > 5 || (p[pl] != '\0' && p[pl] != '/'))
            return -1;
        long port = strtol(p, NULL, 10);
        if (port < 1 || port > 65535)
            return -1;
        snprintf(u->port, sizeof u->port, "%ld", port);
        p += pl;
    } else {
        strcpy(u->port, u->https ? "443" : "80");
    }
    size_t rl = strlen(p);
    while (rl > 0 && p[rl - 1] == '/')
        rl--;
    if (rl >= sizeof u->prefix)
        return -1;
    memcpy(u->prefix, p, rl);
    return 0;
}

/* ---- Response parser ---------------------------------------------------------------------- */

static const char *find_crlf(const char *p, const char *end)
{
    for (; p + 1 < end; p++)
        if (p[0] == '\r' && p[1] == '\n')
            return p;
    return NULL;
}

/* Walks a chunked body in [p, end). When out is non-NULL copies the data there.
 * Returns 1 complete (*n = decoded size), 0 need more, or -(llm_err_t). */
static int dechunk(const char *p, const char *end, int eof, char *out, size_t *n)
{
    size_t total = 0;
    for (;;) {
        const char *eol = find_crlf(p, end);
        if (!eol)
            return eof ? -LLM_ERR_HTTP : (end - p > 1024 ? -LLM_ERR_HTTP : 0);
        size_t size = 0, digits = 0;
        const char *q = p;
        for (; q < eol; q++, digits++) {
            int v;
            if (*q >= '0' && *q <= '9') v = *q - '0';
            else if (*q >= 'a' && *q <= 'f') v = *q - 'a' + 10;
            else if (*q >= 'A' && *q <= 'F') v = *q - 'A' + 10;
            else break;
            size = size * 16 + (size_t)v;
            if (size > LLM_HTTP_MAX_BODY)
                return -LLM_ERR_TOO_LARGE;
        }
        if (digits == 0 || (q < eol && *q != ';' && *q != ' ' && *q != '\t'))
            return -LLM_ERR_HTTP;
        p = eol + 2;
        if (size == 0) {
            /* Trailer section: lines until an empty one. */
            for (;;) {
                const char *t = find_crlf(p, end);
                if (!t)
                    return eof ? -LLM_ERR_HTTP : 0;
                if (t == p) {
                    *n = total;
                    return 1;
                }
                p = t + 2;
            }
        }
        if (total + size > LLM_HTTP_MAX_BODY)
            return -LLM_ERR_TOO_LARGE;
        if ((size_t)(end - p) < size + 2)
            return eof ? -LLM_ERR_HTTP : 0;
        if (p[size] != '\r' || p[size + 1] != '\n')
            return -LLM_ERR_HTTP;
        if (out)
            memcpy(out + total, p, size);
        total += size;
        p += size + 2;
    }
}

int llm_http_parse(const char *raw, size_t len, int eof, int *status, char **body, size_t *body_len)
{
    const char *end = raw + len;
    const char *hend = NULL;
    for (const char *p = raw; p + 3 < end; p++)
        if (memcmp(p, "\r\n\r\n", 4) == 0) {
            hend = p;
            break;
        }
    if (!hend) {
        if (len >= 5 && strncmp(raw, "HTTP/", 5) != 0)
            return -LLM_ERR_HTTP;
        return (eof || len > LLM_HTTP_MAX_HEAD) ? -LLM_ERR_HTTP : 0;
    }
    if ((size_t)(hend - raw) > LLM_HTTP_MAX_HEAD)
        return -LLM_ERR_HTTP;
    /* Status line: HTTP/1.x DDD */
    if (hend - raw < 12 || strncmp(raw, "HTTP/1.", 7) != 0 || raw[8] != ' ')
        return -LLM_ERR_HTTP;
    for (int i = 9; i < 12; i++)
        if (raw[i] < '0' || raw[i] > '9')
            return -LLM_ERR_HTTP;
    if (hend - raw > 12 && raw[12] != ' ' && raw[12] != '\r')
        return -LLM_ERR_HTTP;
    if (memchr(raw, '\0', (size_t)(hend - raw)) != NULL)
        return -LLM_ERR_HTTP;
    int code = (raw[9] - '0') * 100 + (raw[10] - '0') * 10 + (raw[11] - '0');

    int chunked = 0, have_cl = 0;
    size_t cl = 0;
    const char *line = find_crlf(raw, hend + 2) + 2;
    while (line < hend + 2) {
        const char *eol = find_crlf(line, hend + 2);
        const char *colon = memchr(line, ':', (size_t)(eol - line));
        if (colon) {
            size_t nl = (size_t)(colon - line);
            const char *v = colon + 1;
            while (v < eol && (*v == ' ' || *v == '\t'))
                v++;
            const char *ve = eol;
            while (ve > v && (ve[-1] == ' ' || ve[-1] == '\t'))
                ve--;
            if (nl == 14 && strncasecmp(line, "content-length", 14) == 0) {
                if (v == ve)
                    return -LLM_ERR_HTTP;
                size_t x = 0;
                for (const char *q = v; q < ve; q++) {
                    if (*q < '0' || *q > '9')
                        return -LLM_ERR_HTTP;
                    x = x * 10 + (size_t)(*q - '0');
                    if (x > LLM_HTTP_MAX_BODY)
                        return -LLM_ERR_TOO_LARGE;
                }
                if (have_cl && x != cl)   /* conflicting lengths: RFC 9112 says reject */
                    return -LLM_ERR_HTTP;
                cl = x;
                have_cl = 1;
            } else if (nl == 17 && strncasecmp(line, "transfer-encoding", 17) == 0) {
                if (ve - v != 7 || strncasecmp(v, "chunked", 7) != 0)
                    return -LLM_ERR_HTTP;   /* only plain "chunked" is understood; gzip etc. are not */
                chunked = 1;
            }
        }
        line = eol + 2;
    }

    if (chunked && have_cl)
        return -LLM_ERR_HTTP;   /* smuggling shape: do not guess which one wins */
    const char *b = hend + 4;
    size_t avail = (size_t)(end - b), n;
    char *out;
    if (chunked) {
        int r = dechunk(b, end, eof, NULL, &n);
        if (r != 1)
            return r;
        if (!(out = malloc(n + 1)))
            return -LLM_ERR_NOMEM;
        dechunk(b, end, eof, out, &n);
    } else if (have_cl) {
        if (avail < cl)
            return eof ? -LLM_ERR_HTTP : 0;
        n = cl;
        if (!(out = malloc(n + 1)))
            return -LLM_ERR_NOMEM;
        memcpy(out, b, n);
    } else {
        if (avail > LLM_HTTP_MAX_BODY)
            return -LLM_ERR_TOO_LARGE;
        if (!eof)
            return 0;
        n = avail;
        if (!(out = malloc(n + 1)))
            return -LLM_ERR_NOMEM;
        memcpy(out, b, n);
    }
    out[n] = '\0';
    *status = code;
    *body = out;
    *body_len = n;
    return 1;
}

/* ---- Connection --------------------------------------------------------------------------- */

typedef struct {
    int      fd;
    uint64_t deadline_ms;
#ifdef AG_HAVE_TLS
    SSL_CTX *ctx;
    SSL     *ssl;
#endif
} conn_t;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void fail(llm_http_resp_t *r, llm_err_t e, int os_errno, const char *fmt, ...)
{
    r->err = e;
    r->os_errno = os_errno;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r->msg, sizeof r->msg, fmt, ap);
    va_end(ap);
}

/* Waits for events on fd until the deadline: 1 ready, 0 deadline passed, -1 poll error. */
static int wait_fd(int fd, short events, uint64_t deadline_ms)
{
    for (;;) {
        uint64_t now = now_ms();
        if (now >= deadline_ms)
            return 0;
        struct pollfd pf = { .fd = fd, .events = events };
        int r = poll(&pf, 1, (int)(deadline_ms - now));
        if (r > 0)
            return 1;
        if (r < 0 && errno != EINTR)
            return -1;
    }
}

int (*llm_http_resolve)(const char *host, const char *port, const struct addrinfo *hints,
                        struct addrinfo **res);

/* One name lookup, shared by the caller and a detached helper thread. getaddrinfo has no timeout, so the
 * helper runs it and the caller waits on a pipe with the deadline. Whoever drops the last reference frees
 * the struct and any result; the helper writes to the pipe only while the caller still waits.
 * verify on QNX: getaddrinfo is thread-safe and fits the default stack of a detached thread. */
#define LOOKUP_MAX_PENDING 4   /* abandoned lookups still running; beyond it a request fails at once */
static pthread_mutex_t lookup_mu = PTHREAD_MUTEX_INITIALIZER;
static int             lookup_pending;

typedef struct {
    pthread_mutex_t  mu;
    int              refs;        /* 2 while both hold it */
    int              abandoned;   /* the caller gave up: the helper frees the result */
    int              done, g;
    struct addrinfo *res;
    int              wfd;         /* write end, the helper's */
    char             host[256], port[8];
} lookup_t;

static void lookup_unref(lookup_t *l)   /* called with l->mu held; unlocks it */
{
    int last = --l->refs == 0;
    pthread_mutex_unlock(&l->mu);
    if (last) {
        if (l->res)
            freeaddrinfo(l->res);
        pthread_mutex_destroy(&l->mu);
        free(l);
    }
}

static void *lookup_main(void *arg)
{
    lookup_t *l = arg;
    struct addrinfo hints = { .ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM }, *res = NULL;
    int g = llm_http_resolve ? llm_http_resolve(l->host, l->port, &hints, &res)
                             : getaddrinfo(l->host, l->port, &hints, &res);
    pthread_mutex_lock(&l->mu);
    l->done = 1;
    l->g = g;
    l->res = g == 0 ? res : NULL;
    int abandoned = l->abandoned;
    if (!abandoned) {
        ssize_t w;
        do
            w = write(l->wfd, "x", 1);
        while (w < 0 && errno == EINTR);
    }
    close(l->wfd);
    lookup_unref(l);
    if (abandoned) {
        pthread_mutex_lock(&lookup_mu);
        lookup_pending--;
        pthread_mutex_unlock(&lookup_mu);
    }
    return NULL;
}

/* Resolves u within the deadline: 0 with *out (caller frees with freeaddrinfo), -1 with r set. */
static int resolve(const conn_t *c, const llm_url_t *u, struct addrinfo **out, llm_http_resp_t *r)
{
    pthread_mutex_lock(&lookup_mu);
    int busy = lookup_pending >= LOOKUP_MAX_PENDING;
    pthread_mutex_unlock(&lookup_mu);
    if (busy) {   /* a resolver that never answers must not pile up a thread per request */
        fail(r, LLM_ERR_DNS, 0, "earlier name lookups still pending");
        return -1;
    }
    lookup_t *l = calloc(1, sizeof *l);
    int p[2];
    if (!l) {
        fail(r, LLM_ERR_NOMEM, ENOMEM, "name lookup");
        return -1;
    }
    if (pipe(p) != 0) {
        int e = errno;
        free(l);
        fail(r, LLM_ERR_DNS, e, "name lookup: no pipe: %s", strerror(e));
        return -1;
    }
    fcntl(p[0], F_SETFD, FD_CLOEXEC);   /* not inherited by the attack probe's shell */
    fcntl(p[1], F_SETFD, FD_CLOEXEC);
    pthread_mutex_init(&l->mu, NULL);
    l->refs = 2;
    l->wfd = p[1];
    snprintf(l->host, sizeof l->host, "%s", u->host);
    snprintf(l->port, sizeof l->port, "%s", u->port);
    pthread_attr_t at;
    pthread_t th;
    int e = pthread_attr_init(&at);
    if (e == 0) {
        pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
        e = pthread_create(&th, &at, lookup_main, l);
        pthread_attr_destroy(&at);
    }
    if (e != 0) {
        close(p[0]);
        close(p[1]);
        pthread_mutex_destroy(&l->mu);
        free(l);
        fail(r, LLM_ERR_DNS, e, "name lookup: no thread: %s", strerror(e));
        return -1;
    }
    int w = wait_fd(p[0], POLLIN, c->deadline_ms);
    int we = errno;
    pthread_mutex_lock(&l->mu);
    if (!l->done) {
        l->abandoned = 1;   /* set before the read end closes: the helper then never writes to it */
        lookup_unref(l);
        pthread_mutex_lock(&lookup_mu);
        lookup_pending++;
        pthread_mutex_unlock(&lookup_mu);
        close(p[0]);
        if (w < 0)
            fail(r, LLM_ERR_DNS, we, "name lookup: poll failed");
        else
            fail(r, LLM_ERR_TIMEOUT, 0, "name lookup did not finish in time");
        return -1;
    }
    int g = l->g;
    *out = l->res;
    l->res = NULL;
    lookup_unref(l);
    close(p[0]);
    if (g != 0) {
        fail(r, LLM_ERR_DNS, 0, "%s", gai_strerror(g));
        return -1;
    }
    return 0;
}

static int tcp_connect(conn_t *c, const llm_url_t *u, llm_http_resp_t *r)
{
    struct addrinfo *res;
    if (resolve(c, u, &res, r) != 0)
        return -1;
    int last = ECONNREFUSED;
    for (struct addrinfo *a = res; a; a = a->ai_next) {
        int fd = socket(a->ai_family, a->ai_socktype, a->ai_protocol);
        if (fd < 0) {
            last = errno;
            continue;
        }
        int fl = fcntl(fd, F_GETFL, 0);
        if (fl < 0 || fcntl(fd, F_SETFL, fl | O_NONBLOCK) < 0) {
            last = errno;
            close(fd);
            continue;
        }
        if (connect(fd, a->ai_addr, a->ai_addrlen) == 0) {
            c->fd = fd;
            freeaddrinfo(res);
            return 0;
        }
        if (errno == EINPROGRESS) {
            int w = wait_fd(fd, POLLOUT, c->deadline_ms);
            if (w == 0) {
                close(fd);
                freeaddrinfo(res);
                fail(r, LLM_ERR_TIMEOUT, 0, "connect did not finish in time");
                return -1;
            }
            int soerr = 0;
            socklen_t sl = sizeof soerr;
            if (w > 0 && getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) == 0 && soerr == 0) {
                c->fd = fd;
                freeaddrinfo(res);
                return 0;
            }
            last = w < 0 ? errno : soerr;
        } else {
            last = errno;
        }
        close(fd);
    }
    freeaddrinfo(res);
    fail(r, LLM_ERR_CONNECT, last, "%s", strerror(last));
    return -1;
}

#ifdef AG_HAVE_TLS
static void tls_reason(char *buf, size_t n)
{
    unsigned long e = ERR_get_error();
    if (e)
        ERR_error_string_n(e, buf, n);
    else
        snprintf(buf, n, "handshake failed");
    ERR_clear_error();
}

/* Waits as SSL asks after a non-blocking call. 1 retry, 0 timeout, -1 fatal. */
static int tls_wait(conn_t *c, int ret)
{
    int e = SSL_get_error(c->ssl, ret);
    if (e == SSL_ERROR_WANT_READ)
        return wait_fd(c->fd, POLLIN, c->deadline_ms);
    if (e == SSL_ERROR_WANT_WRITE)
        return wait_fd(c->fd, POLLOUT, c->deadline_ms);
    return -1;
}

/* Handshake with peer and hostname verification. No application byte is written before it passes. */
static int tls_start(conn_t *c, const llm_url_t *u, const char *ca_file, llm_http_resp_t *r)
{
    char why[120];
    ERR_clear_error();
    c->ctx = SSL_CTX_new(TLS_client_method());
    /* verify on QNX: OpenSSL 3 API (SSL_CTX_set_min_proto_version, SSL_set1_host, SSL_get0_peer_certificate, SSL_OP_IGNORE_UNEXPECTED_EOF) */
    if (!c->ctx || SSL_CTX_set_min_proto_version(c->ctx, TLS1_2_VERSION) != 1) {
        tls_reason(why, sizeof why);
        fail(r, LLM_ERR_TLS, 0, "context: %s", why);
        return -1;
    }
#ifdef SSL_OP_IGNORE_UNEXPECTED_EOF
    /* Servers often close without close_notify; framing still decides whether the body is whole. */
    SSL_CTX_set_options(c->ctx, SSL_OP_IGNORE_UNEXPECTED_EOF);
#endif
    SSL_CTX_set_verify(c->ctx, SSL_VERIFY_PEER, NULL);
    /* verify on QNX: the image has a CA bundle at ca_file (default /data/agentguard/ca-bundle.crt);
     * OpenSSL's default verify paths, used when ca_file is empty, may be empty there */
    int ok = (ca_file && *ca_file) ? SSL_CTX_load_verify_locations(c->ctx, ca_file, NULL)
                                   : SSL_CTX_set_default_verify_paths(c->ctx);
    if (ok != 1) {
        tls_reason(why, sizeof why);
        fail(r, LLM_ERR_TLS, 0, "CA: %s", why);
        return -1;
    }
    c->ssl = SSL_new(c->ctx);
    /* SSL_set1_host accepts IP literals too (OpenSSL >= 1.1.0); SNI is only sent for names. */
    if (!c->ssl || SSL_set_fd(c->ssl, c->fd) != 1 || SSL_set1_host(c->ssl, u->host) != 1 ||
        (strspn(u->host, "0123456789.") != strlen(u->host) && strchr(u->host, ':') == NULL &&
         SSL_set_tlsext_host_name(c->ssl, u->host) != 1)) {
        tls_reason(why, sizeof why);
        fail(r, LLM_ERR_TLS, 0, "setup: %s", why);
        return -1;
    }
    for (;;) {
        int ret = SSL_connect(c->ssl);
        if (ret == 1)
            break;
        int w = tls_wait(c, ret);
        if (w == 0) {
            fail(r, LLM_ERR_TIMEOUT, 0, "TLS handshake did not finish in time");
            return -1;
        }
        if (w < 0) {
            long v = SSL_get_verify_result(c->ssl);
            if (v != X509_V_OK) {
                ERR_clear_error();
                fail(r, LLM_ERR_TLS, 0, "%s", X509_verify_cert_error_string(v));
            } else {
                tls_reason(why, sizeof why);
                fail(r, LLM_ERR_TLS, 0, "%s", why);
            }
            return -1;
        }
    }
#if OPENSSL_VERSION_NUMBER >= 0x30000000L
    int have_cert = SSL_get0_peer_certificate(c->ssl) != NULL;
#else
    X509 *pc = SSL_get_peer_certificate(c->ssl);
    int have_cert = pc != NULL;
    X509_free(pc);
#endif
    if (!have_cert || SSL_get_verify_result(c->ssl) != X509_V_OK) {
        fail(r, LLM_ERR_TLS, 0, "peer not verified");
        return -1;
    }
    return 0;
}
#endif

static void conn_close(conn_t *c)
{
#ifdef AG_HAVE_TLS
    if (c->ssl)
        SSL_free(c->ssl);
    if (c->ctx)
        SSL_CTX_free(c->ctx);
#endif
    if (c->fd >= 0)
        close(c->fd);
}

static int conn_write_all(conn_t *c, const char *p, size_t n, llm_http_resp_t *r)
{
    while (n > 0) {
        long k;
#ifdef AG_HAVE_TLS
        if (c->ssl) {
            ERR_clear_error();
            k = SSL_write(c->ssl, p, n > INT32_MAX ? INT32_MAX : (int)n);
            if (k <= 0) {
                int w = tls_wait(c, (int)k);
                if (w > 0)
                    continue;
                if (w == 0)
                    fail(r, LLM_ERR_TIMEOUT, 0, "send did not finish in time");
                else
                    fail(r, LLM_ERR_SEND, 0, "TLS write failed")   /* SSL_write does not promise errno */;
                return -1;
            }
        } else
#endif
        {
            k = send(c->fd, p, n, MSG_NOSIGNAL);
            if (k < 0) {
                if (errno == EINTR)
                    continue;
                if (errno != EAGAIN && errno != EWOULDBLOCK) {
                    fail(r, LLM_ERR_SEND, errno, "%s", strerror(errno));
                    return -1;
                }
                int w = wait_fd(c->fd, POLLOUT, c->deadline_ms);
                if (w <= 0) {
                    if (w == 0)
                        fail(r, LLM_ERR_TIMEOUT, 0, "send did not finish in time");
                    else
                        fail(r, LLM_ERR_SEND, errno, "%s", strerror(errno));
                    return -1;
                }
                continue;
            }
        }
        p += k;
        n -= (size_t)k;
    }
    return 0;
}

/* Reads into buf: >0 bytes, 0 peer closed, -1 error (r set). */
static long conn_read(conn_t *c, char *buf, size_t n, llm_http_resp_t *r)
{
    for (;;) {
        long k;
#ifdef AG_HAVE_TLS
        if (c->ssl) {
            ERR_clear_error();
            k = SSL_read(c->ssl, buf, (int)n);
            if (k > 0)
                return k;
            int e = SSL_get_error(c->ssl, (int)k);
            if (e == SSL_ERROR_ZERO_RETURN)
                return 0;
            int w = tls_wait(c, (int)k);
            if (w > 0)
                continue;
            if (w == 0)
                fail(r, LLM_ERR_TIMEOUT, 0, "reply did not arrive in time");
            else
                fail(r, LLM_ERR_RECV, 0, "TLS read failed")   /* SSL_read does not promise errno */;
            return -1;
        }
#endif
        k = recv(c->fd, buf, n, 0);
        if (k >= 0)
            return k;
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            fail(r, LLM_ERR_RECV, errno, "%s", strerror(errno));
            return -1;
        }
        int w = wait_fd(c->fd, POLLIN, c->deadline_ms);
        if (w <= 0) {
            if (w == 0)
                fail(r, LLM_ERR_TIMEOUT, 0, "reply did not arrive in time");
            else
                fail(r, LLM_ERR_RECV, errno, "%s", strerror(errno));
            return -1;
        }
    }
}

/* ---- Request ------------------------------------------------------------------------------ */

/* extra_headers must be whole "Name: value\r\n" lines: no bare CR or LF and no blank line, or a caller
 * could smuggle a second request through it. */
static int headers_ok(const char *h)
{
    size_t n = strlen(h);
    if (n == 0)
        return 1;
    if (n < 2 || h[n - 2] != '\r' || h[n - 1] != '\n')
        return 0;
    for (size_t i = 0; i < n; i++) {
        if (h[i] == '\r' && (h[i + 1] != '\n' || i + 2 == 0 || (i + 2 < n && (h[i + 2] == '\r' || h[i + 2] == '\n'))))
            return 0;
        if (h[i] == '\n' && (i == 0 || h[i - 1] != '\r'))
            return 0;
    }
    return h[0] != '\r' && h[0] != '\n';
}

void (*llm_http_after_send)(const char *req, size_t n);

/* Zeroes n bytes in a way the compiler cannot drop (the request holds the Authorization header).
 * Same as ag_wipe in llm_conf.c, kept here so llm_probe links llm_http.c alone. */
static void wipe(void *p, size_t n)
{
    volatile unsigned char *b = p;
    while (n--)
        *b++ = 0;
}

int llm_http_post(const llm_http_cfg_t *cfg, const char *path, const char *extra_headers,
                  const char *body, size_t body_len, llm_http_resp_t *out)
{
    memset(out, 0, sizeof *out);
    llm_url_t u;
    if (!cfg || llm_url_parse(cfg->base_url, &u) != 0) {
        fail(out, LLM_ERR_URL, 0, "bad base_url");
        return -1;
    }
    if (!path || path[0] != '/' || strpbrk(path, " \t\r\n") != NULL) {
        fail(out, LLM_ERR_URL, 0, "bad path");
        return -1;
    }
    if (u.https != (cfg->tls != 0)) {
        fail(out, LLM_ERR_URL, 0, cfg->tls ? "tls=on needs an https base_url"
                                           : "tls=off needs an http base_url");
        return -1;
    }
#ifndef AG_HAVE_TLS
    if (u.https) {
        fail(out, LLM_ERR_TLS, 0, "built without TLS");
        return -1;
    }
#endif
    int timeout_s = cfg->timeout_s > 0 ? cfg->timeout_s : 20;
    conn_t c = { .fd = -1, .deadline_ms = now_ms() + (uint64_t)timeout_s * 1000u };

    /* Host header carries the port only when it is not the scheme's default. */
    int def_port = strcmp(u.port, u.https ? "443" : "80") == 0;
    const char *fmt = "POST %s%s HTTP/1.1\r\nHost: %s%s%s\r\nContent-Type: application/json\r\n"
                      "Accept: application/json\r\nContent-Length: %zu\r\nConnection: close\r\n%s\r\n";
    const char *xh = extra_headers ? extra_headers : "";
    if (!headers_ok(xh)) {
        fail(out, LLM_ERR_URL, 0, "bad extra header");
        return -1;
    }
    int hl = snprintf(NULL, 0, fmt, u.prefix, path, u.host, def_port ? "" : ":",
                      def_port ? "" : u.port, body_len, xh);
    char *req = hl < 0 ? NULL : malloc((size_t)hl + body_len + 1);
    char *raw = malloc(LLM_HTTP_MAX_BODY + LLM_HTTP_MAX_HEAD);
    if (!req || !raw) {
        free(req);
        free(raw);
        fail(out, LLM_ERR_NOMEM, 0, "out of memory");
        return -1;
    }
    snprintf(req, (size_t)hl + 1, fmt, u.prefix, path, u.host, def_port ? "" : ":",
             def_port ? "" : u.port, body_len, xh);
    if (body_len)
        memcpy(req + hl, body, body_len);

    int rc = -1;
    size_t len = 0, cap = LLM_HTTP_MAX_BODY + LLM_HTTP_MAX_HEAD;
    if (tcp_connect(&c, &u, out) != 0)
        goto done;
#ifdef AG_HAVE_TLS
    if (u.https && tls_start(&c, &u, cfg->ca_file, out) != 0)
        goto done;
#endif
    int wr = conn_write_all(&c, req, (size_t)hl + body_len, out);
    wipe(req, (size_t)hl + body_len);   /* spec: the request buffer is zeroed after send */
    if (llm_http_after_send)
        llm_http_after_send(req, (size_t)hl + body_len);
    if (wr != 0)
        goto done;

    for (;;) {
        if (len == cap) {
            fail(out, LLM_ERR_TOO_LARGE, 0, "reply over %u bytes", (unsigned)cap);
            goto done;
        }
        long k = conn_read(&c, raw + len, cap - len, out);
        if (k < 0)
            goto done;
        len += (size_t)k;
        int p = llm_http_parse(raw, len, k == 0, &out->status, &out->body, &out->body_len);
        if (p == 1) {
            rc = 0;
            break;
        }
        if (p == 0 && now_ms() >= c.deadline_ms) {   /* data keeps arriving but the reply is not complete */
            fail(out, LLM_ERR_TIMEOUT, 0, "reply did not arrive in time");
            goto done;
        }
        if (p < 0) {
            fail(out, (llm_err_t)-p, 0, p == -LLM_ERR_TOO_LARGE ? "body over %u bytes"
                                                                 : "malformed or truncated reply",
                 (unsigned)LLM_HTTP_MAX_BODY);
            goto done;
        }
    }
done:
    conn_close(&c);
    wipe(req, (size_t)hl + body_len);   /* also when connect or TLS failed before the send */
    wipe(raw, len);                     /* the reply can echo the key */
    free(req);
    free(raw);
    if (rc != 0) {
        out->status = 0;
        free(out->body);
        out->body = NULL;
        out->body_len = 0;
    }
    return rc;
}

void llm_http_resp_free(llm_http_resp_t *r)
{
    if (r) {
        free(r->body);
        r->body = NULL;
        r->body_len = 0;
    }
}

int llm_http_chat(void *ctx, const char *request_json, char **response_json,
                  int *http_code, char *err, size_t errlen)
{
    const llm_http_ctx_t *x = ctx;
    llm_http_resp_t r;
    *response_json = NULL;
    *http_code = 0;
    if (llm_http_post(&x->cfg, "/chat/completions", x->extra_headers, request_json,
                      request_json ? strlen(request_json) : 0, &r) == 0) {
        if (memchr(r.body, '\0', r.body_len)) {   /* the tool loop reads the body as a C string */
            llm_http_resp_free(&r);
            if (errlen)
                snprintf(err, errlen, "http: NUL byte in the reply body");
            return EPROTO;
        }
        *response_json = r.body;
        *http_code = r.status;
        if (errlen)
            err[0] = '\0';
        return 0;
    }
    if (errlen)
        snprintf(err, errlen, "%s: %s", llm_err_name(r.err), r.msg);
    switch (r.err) {
    case LLM_ERR_URL:       return EINVAL;
    case LLM_ERR_DNS:       return EHOSTUNREACH;
    case LLM_ERR_CONNECT:   return r.os_errno ? r.os_errno : ECONNREFUSED;
    case LLM_ERR_SEND:
    case LLM_ERR_RECV:      return EIO;
    case LLM_ERR_TIMEOUT:   return ETIMEDOUT;
    case LLM_ERR_TOO_LARGE: return EMSGSIZE;
    case LLM_ERR_NOMEM:     return ENOMEM;
    default:                return EPROTO;   /* tls, http */
    }
}
