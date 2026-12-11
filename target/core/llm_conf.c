/* SPDX-License-Identifier: MIT */
#include "llm_conf.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LINE_MAX_  1024        /* longer lines are an error */
#define FILE_MAX_  (64 * 1024)

void ag_wipe(void *p, size_t n)
{
    volatile unsigned char *b = p;
    while (n--)
        *b++ = 0;
}

void llm_conf_clear(llm_conf_t *c)
{
    ag_wipe(c, sizeof *c);
}

void llm_conf_defaults(llm_conf_t *c)
{
    memset(c, 0, sizeof *c);
    snprintf(c->base_url, sizeof c->base_url, "https://api.deepseek.com");
    snprintf(c->model, sizeof c->model, "deepseek-chat");
    snprintf(c->api_key_file, sizeof c->api_key_file, "/data/agentguard/llm.key");
    c->tls = 1;
    snprintf(c->ca_file, sizeof c->ca_file, "/data/agentguard/ca-bundle.crt");
    c->timeout_s = 20;
    c->temperature = 0.2;
    c->max_tool_calls = 6;
    snprintf(c->manifest_file, sizeof c->manifest_file, "/data/agentguard/manifest.json");
}

static int is_space(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' || ch == '\f';
}

static char *trim(char *s)
{
    while (is_space(*s))
        s++;
    size_t n = strlen(s);
    while (n > 0 && is_space(s[n - 1]))
        s[--n] = '\0';
    return s;
}

/* Whole-string decimal integer in [lo, hi]. */
static int parse_int(const char *v, int lo, int hi, int *out)
{
    if (!*v)
        return -1;
    long n = 0;
    for (const char *p = v; *p; p++) {
        if (*p < '0' || *p > '9')
            return -1;
        n = n * 10 + (*p - '0');
        if (n > hi)
            return -1;
    }
    if (n < lo)
        return -1;
    *out = (int)n;
    return 0;
}

static int set_str(char *dst, size_t cap, const char *v)
{
    if (strlen(v) >= cap)
        return -1;
    memcpy(dst, v, strlen(v) + 1);
    return 0;
}

enum { K_BASE_URL, K_MODEL, K_API_KEY_FILE, K_TLS, K_CA_FILE, K_TIMEOUT_S, K_TEMPERATURE,
       K_MAX_TOOL_CALLS, K_MANIFEST_FILE, K_COUNT };
static const char *const key_names[K_COUNT] = { "base_url", "model", "api_key_file", "tls", "ca_file",
    "timeout_s", "temperature", "max_tool_calls", "manifest_file" };

/* Applies one value; returns NULL or the reason it is bad (never quoting the value). */
static const char *apply(llm_conf_t *c, int k, const char *v)
{
    switch (k) {
    case K_BASE_URL:
        if (strncmp(v, "http://", 7) != 0 && strncmp(v, "https://", 8) != 0)
            return "base_url must start with http:// or https://";
        return set_str(c->base_url, sizeof c->base_url, v) ? "value too long" : NULL;
    case K_MODEL:
        if (!*v)
            return "model is empty";
        return set_str(c->model, sizeof c->model, v) ? "value too long" : NULL;
    case K_API_KEY_FILE:
        return set_str(c->api_key_file, sizeof c->api_key_file, v) ? "value too long" : NULL;
    case K_TLS:
        if (strcmp(v, "on") == 0)
            c->tls = 1;
        else if (strcmp(v, "off") == 0)
            c->tls = 0;
        else
            return "tls must be on or off";
        return NULL;
    case K_CA_FILE:
        return set_str(c->ca_file, sizeof c->ca_file, v) ? "value too long" : NULL;
    case K_TIMEOUT_S:
        return parse_int(v, 1, 3600, &c->timeout_s) ? "timeout_s must be an integer 1-3600" : NULL;
    case K_TEMPERATURE: {
        char *end = NULL;
        errno = 0;
        double t = strtod(v, &end);
        if (!*v || *end || errno || !(t >= 0.0 && t <= 2.0))
            return "temperature must be a number 0-2";
        c->temperature = t;
        return NULL;
    }
    case K_MAX_TOOL_CALLS:
        return parse_int(v, 1, 64, &c->max_tool_calls) ? "max_tool_calls must be an integer 1-64" : NULL;
    case K_MANIFEST_FILE:
        if (!*v)
            return "manifest_file is empty";
        return set_str(c->manifest_file, sizeof c->manifest_file, v) ? "value too long" : NULL;
    }
    return "unknown key";
}

static int parse_inplace(llm_conf_t *c, const char *text, char *err, size_t errlen)
{
    llm_conf_defaults(c);
    int seen[K_COUNT] = { 0 };
    char line[LINE_MAX_];
    int lineno = 0;
    const char *p = text;
    while (*p) {
        lineno++;
        const char *nl = strchr(p, '\n');
        size_t len = nl ? (size_t)(nl - p) : strlen(p);
        const char *why = NULL;
        if (len >= sizeof line) {
            why = "line too long";
        } else {
            memcpy(line, p, len);
            line[len] = '\0';
            char *hash = strchr(line, '#');
            if (hash)
                *hash = '\0';
            char *s = trim(line);
            char *eq = strchr(s, '=');
            if (!*s) {
                /* blank or comment */
            } else if (!eq) {
                why = "expected key = value";
            } else {
                *eq = '\0';
                char *k = trim(s), *v = trim(eq + 1);
                int ki = -1;
                for (int i = 0; i < K_COUNT; i++)
                    if (strcmp(k, key_names[i]) == 0)
                        ki = i;
                if (ki < 0)
                    why = "unknown key";
                else if (seen[ki])
                    why = "duplicate key";
                else {
                    seen[ki] = 1;
                    why = apply(c, ki, v);
                }
            }
        }
        ag_wipe(line, sizeof line);   /* a bad line might hold a pasted key */
        if (why) {
            snprintf(err, errlen, "line %d: %s", lineno, why);
            return -1;
        }
        p += len;
        if (*p == '\n')
            p++;
    }
    return 0;
}

/* A bad line fails the whole load, and then nothing of the half-read file is left in c. */
int llm_conf_parse(llm_conf_t *c, const char *text, char *err, size_t errlen)
{
    int rc = parse_inplace(c, text, err, errlen);
    if (rc != 0)
        llm_conf_defaults(c);
    return rc;
}

/* Opens a regular file without blocking on a FIFO or device that has no writer. */
static int open_regular(const char *path)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0)
        return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    return fd;
}

int llm_conf_load(llm_conf_t *c, const char *path, char *err, size_t errlen)
{
    llm_conf_defaults(c);
    int cfd = open_regular(path);
    FILE *f = cfd >= 0 ? fdopen(cfd, "r") : NULL;
    if (!f) {
        if (cfd >= 0)
            close(cfd);
        snprintf(err, errlen, "cannot read %s: %s", path, strerror(errno));
        return -1;
    }
    char *buf = malloc(FILE_MAX_ + 1);
    if (!buf) {
        fclose(f);
        snprintf(err, errlen, "out of memory");
        return -1;
    }
    size_t n = fread(buf, 1, FILE_MAX_ + 1, f);
    int rerr = ferror(f);
    fclose(f);
    int rc = -1;
    if (rerr) {
        snprintf(err, errlen, "cannot read %s", path);
    } else if (n > FILE_MAX_) {
        snprintf(err, errlen, "%s is too large", path);
    } else if (memchr(buf, '\0', n)) {
        snprintf(err, errlen, "%s contains a NUL byte", path);
    } else {
        buf[n] = '\0';
        char why[128];
        rc = llm_conf_parse(c, buf, why, sizeof why);
        if (rc != 0)
            snprintf(err, errlen, "llm.conf %s", why);
    }
    ag_wipe(buf, FILE_MAX_ + 1);
    free(buf);
    return rc;
}

int llm_conf_read_key(llm_conf_t *c, char *err, size_t errlen)
{
    ag_wipe(c->api_key, sizeof c->api_key);
    if (!c->api_key_file[0])
        return 0;                                 /* spec: empty api_key_file = no key */
    /* The messages below never quote api_key_file: a key pasted there by mistake must not reach a reply or log. */
    int fd = open_regular(c->api_key_file);
    if (fd < 0) {
        snprintf(err, errlen, "cannot read key file: %s", errno == EINVAL ? "not a regular file" : strerror(errno));
        return -1;
    }
    /* read() straight into the struct: no stdio buffer keeps a copy of the key. */
    size_t got = 0;
    const char *why = NULL;
    for (;;) {
        if (got == sizeof c->api_key) {
            why = "key file is too long";
            break;
        }
        ssize_t r = read(fd, c->api_key + got, sizeof c->api_key - got);
        if (r < 0 && errno == EINTR)
            continue;
        if (r < 0) {
            why = "cannot read key file";
            break;
        }
        if (r == 0)
            break;
        got += (size_t)r;
    }
    close(fd);
    if (!why) {
        c->api_key[got] = '\0';
        size_t start = 0;
        while (start < got && is_space(c->api_key[start]))
            start++;
        while (got > start && is_space(c->api_key[got - 1]))
            got--;
        if (got == start)
            why = "key file is empty";
        for (size_t i = start; !why && i < got; i++) {
            unsigned char ch = (unsigned char)c->api_key[i];
            if (ch < 0x21 || ch > 0x7e)
                why = "key file has invalid characters";   /* would break the header */
        }
        if (!why) {
            memmove(c->api_key, c->api_key + start, got - start);
            ag_wipe(c->api_key + (got - start), sizeof c->api_key - (got - start));
        }
    }
    if (why) {
        ag_wipe(c->api_key, sizeof c->api_key);
        snprintf(err, errlen, "%s", why);
        return -1;
    }
    return 0;
}
