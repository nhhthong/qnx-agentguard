/* SPDX-License-Identifier: MIT */
#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "proto_line.h"

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0   /* SIGPIPE is ignored in server_run as well */
#endif

typedef struct {
    int            fd;
    int            slot;
    line_handler_t handler;
    void          *ctx;
} conn_t;

static pthread_mutex_t count_mu = PTHREAD_MUTEX_INITIALIZER;   /* guards conn_fd, overflow_fd, refuse_until_ms */
static int conn_fd[AG_MAX_CONN];   /* fd + 1 of an open connection, 0 = free slot */
static uint64_t refuse_until_ms;
static int overflow_fd;            /* fd + 1 of the one overflow connection (operator ESTOP path), 0 = none */

#define OVERFLOW_WAIT_MS  1000     /* how long an overflow connection may take to send its one line */
#define OVERFLOW_DRAIN_MS 200      /* total drain time after its reply */

typedef struct { unsigned refuse_ms; void (*die)(void *); void *arg; } restart_t;
static _Thread_local restart_t pending_restart;   /* verify on QNX: _Thread_local in the C11 mode qcc uses */

void server_restart_after_reply(unsigned refuse_ms, void (*die)(void *), void *arg)
{
    pending_restart = (restart_t){ refuse_ms, die, arg };
}

static uint64_t mono_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000ULL + (uint64_t)ts.tv_nsec / 1000000ULL;
}

static void release_slot(int slot)   /* before close(): the closer must never shut down a reused fd */
{
    pthread_mutex_lock(&count_mu);
    conn_fd[slot] = 0;
    pthread_mutex_unlock(&count_mu);
}

/* Open the refusal window, then FIN every connection. Their threads see EOF and clean up. */
static void drop_all_connections(unsigned refuse_ms)
{
    pthread_mutex_lock(&count_mu);
    refuse_until_ms = mono_ms() + refuse_ms;
    for (int i = 0; i < AG_MAX_CONN; i++)
        if (conn_fd[i] > 0)
            shutdown(conn_fd[i] - 1, SHUT_RDWR);
    if (overflow_fd > 0)
        shutdown(overflow_fd - 1, SHUT_RDWR);
    pthread_mutex_unlock(&count_mu);
}

static int send_all(int fd, const char *buf, size_t len)
{
    while (len > 0) {
        ssize_t n = send(fd, buf, len, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        buf += n;
        len -= (size_t)n;
    }
    return 0;
}

/* One send for the reply and its newline: a second small send would wait for the peer's delayed
 * ACK (Nagle), about 40 ms per request. */
static int send_line(int fd, const char *s)
{
    size_t len = strlen(s);
    char small[512];
    char *buf = len + 1 <= sizeof small ? small : malloc(len + 1);
    if (!buf)
        return send_all(fd, s, len) == 0 && send_all(fd, "\n", 1) == 0 ? 0 : -1;
    memcpy(buf, s, len);
    buf[len] = '\n';
    int rc = send_all(fd, buf, len + 1);
    if (buf != small)
        free(buf);
    return rc;
}

/* Close after an error reply without losing it: closing with unread input sends RST, which can
 * discard the reply on the peer. Half-close, drain briefly, then close. */
static void close_after_reply(int fd, int slot)   /* the slot stays taken until the drain is over */
{
    shutdown(fd, SHUT_WR);
    struct timeval tv = { 0, 200000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    char sink[1024];
    for (int i = 0; i < 64 && recv(fd, sink, sizeof sink, 0) > 0; i++)
        ;
    release_slot(slot);
    close(fd);
}

static void *conn_main(void *arg)
{
    conn_t c = *(conn_t *)arg;
    free(arg);
    char buf[AG_LINE_MAX + 2];   /* the limit counts the line without its CR LF; room for the CR */
    size_t used = 0;
    int too_long = 0;

    for (;;) {
        ssize_t n = recv(c.fd, buf + used, sizeof buf - used, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        used += (size_t)n;

        size_t start = 0;
        int closing = 0;
        for (size_t i = 0; i < used && !closing && !too_long; i++) {
            if (buf[i] != '\n') continue;
            size_t len = i - start;
            if (len > 0 && buf[i - 1] == '\r') len--;
            if (len > AG_LINE_MAX) { too_long = 1; break; }
            buf[i] = '\0';
            if (memchr(buf + start, '\0', i - start)) {   /* a C string would drop the rest */
                closing = send_line(c.fd,
                    "{\"ok\":false,\"error\":\"NUL byte in request\"}") != 0;
            } else {
                pending_restart.die = NULL;
                char *reply = c.handler(c.ctx, buf + start);
                closing = send_line(c.fd, reply) != 0;
                free(reply);
                if (pending_restart.die) {   /* reply is out: now the simulated process dies */
                    drop_all_connections(pending_restart.refuse_ms);   /* window first: no DRIVE re-arms keepalive after die */
                    pending_restart.die(pending_restart.arg);
                    pending_restart.die = NULL;
                    closing = 1;
                }
            }
            start = i + 1;
        }
        if (closing) break;
        memmove(buf, buf + start, used - start);
        used -= start;
        if (too_long || used > AG_LINE_MAX + 1) {   /* over the limit, or no newline within it */
            send_line(c.fd, "{\"ok\":false,\"error\":\"line too long\"}");
            close_after_reply(c.fd, c.slot);
            c.fd = -1;
            break;
        }
    }
    if (c.fd >= 0) {
        release_slot(c.slot);
        close(c.fd);
    }
    return NULL;
}

/* Sets the receive timeout to what is left until deadline_ms; 0 once it has passed. */
static int recv_until(int fd, uint64_t deadline_ms)
{
    uint64_t now = mono_ms();
    if (now >= deadline_ms) return 0;
    uint64_t left = deadline_ms - now;   /* at least 1 ms: never the {0, 0} that means no timeout */
    struct timeval tv = { (time_t)(left / 1000), (suseconds_t)(left % 1000) * 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    return 1;
}

/* All slots taken: one connection at a time may still carry the operator's ESTOP (T-24, D-19). It gets
 * OVERFLOW_WAIT_MS to send one line; ESTOP is run and answered, anything else is refused; then it closes,
 * after a drain capped at OVERFLOW_DRAIN_MS in total so a trickling peer cannot hold the slot. */
static void *overflow_main(void *arg)
{
    conn_t c = *(conn_t *)arg;
    free(arg);
    char buf[AG_LINE_MAX + 3];   /* the longest line plus CR LF, and room for the terminator */
    size_t used = 0;
    char *nl = NULL;
    uint64_t deadline = mono_ms() + OVERFLOW_WAIT_MS;

    while (!nl && used < sizeof buf - 1 && recv_until(c.fd, deadline)) {
        ssize_t n = recv(c.fd, buf + used, sizeof buf - 1 - used, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        nl = memchr(buf + used, '\n', (size_t)n);
        used += (size_t)n;
    }

    char *reply = NULL;
    if (nl && !memchr(buf, '\0', (size_t)(nl - buf))) {
        *nl = '\0';
        request_t r;
        char err[64];
        if (proto_parse(buf, &r, err, sizeof err) == 0 && r.kind == REQ_ESTOP)
            reply = c.handler(c.ctx, buf);   /* ESTOP never asks for a restart */
    }
    send_line(c.fd, reply ? reply : "{\"ok\":false,\"error\":\"too many connections\"}");
    free(reply);

    shutdown(c.fd, SHUT_WR);   /* drain briefly so a close with unread input does not reset the reply */
    uint64_t drain_end = mono_ms() + OVERFLOW_DRAIN_MS;
    char sink[1024];
    while (recv_until(c.fd, drain_end) && recv(c.fd, sink, sizeof sink, 0) > 0)
        ;
    pthread_mutex_lock(&count_mu);
    overflow_fd = 0;   /* before close(): drop_all_connections must never shut down a reused fd */
    pthread_mutex_unlock(&count_mu);
    close(c.fd);
    return NULL;
}

int server_run(const char *bind_addr, int port, line_handler_t handler, void *ctx)
{
    signal(SIGPIPE, SIG_IGN);
    int ls = socket(AF_INET, SOCK_STREAM, 0);
    if (ls < 0) return -1;
    int one = 1;
    setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons((uint16_t)port);
    if (inet_pton(AF_INET, bind_addr, &sa.sin_addr) != 1) {
        close(ls);
        errno = EINVAL;
        return -1;
    }
    if (bind(ls, (struct sockaddr *)&sa, sizeof sa) < 0 || listen(ls, AG_MAX_CONN) < 0) {
        int e = errno;
        close(ls);
        errno = e;
        return -1;
    }

    for (;;) {
        int fd = accept(ls, NULL, NULL);
        if (fd < 0) {
            if (errno != EINTR && errno != ECONNABORTED) {
                struct timespec backoff = { 0, 10000000L };   /* EMFILE and friends: back off */
                nanosleep(&backoff, NULL);
            }
            continue;
        }
        pthread_mutex_lock(&count_mu);
        int slot = -1, overflow = 0, refusing = mono_ms() < refuse_until_ms;
        for (int i = 0; i < AG_MAX_CONN && !refusing && slot < 0; i++)
            if (conn_fd[i] == 0) slot = i;
        if (slot >= 0) conn_fd[slot] = fd + 1;
        else if (!refusing && overflow_fd == 0) { overflow_fd = fd + 1; overflow = 1; }
        pthread_mutex_unlock(&count_mu);
        if (refusing) {   /* simulated restart: reset the connection, no reply */
            struct linger lg = { 1, 0 };
            setsockopt(fd, SOL_SOCKET, SO_LINGER, &lg, sizeof lg);   /* verify on QNX: SO_LINGER 0 sends a reset */
            close(fd);
            continue;
        }
        if (overflow) {
            conn_t *o = malloc(sizeof *o);
            pthread_t th;
            if (o) {
                o->fd = fd; o->slot = -1; o->handler = handler; o->ctx = ctx;
            }
            if (o && pthread_create(&th, NULL, overflow_main, o) == 0) {
                pthread_detach(th);
                continue;
            }
            free(o);
            pthread_mutex_lock(&count_mu);
            overflow_fd = 0;
            pthread_mutex_unlock(&count_mu);
        }
        if (slot < 0) {
            send_line(fd, "{\"ok\":false,\"error\":\"too many connections\"}");
            shutdown(fd, SHUT_WR);   /* no drain here: it would stall the accept loop */
            close(fd);
            continue;
        }
        conn_t *c = malloc(sizeof *c);
        pthread_t th;
        if (c) {
            c->fd = fd; c->slot = slot; c->handler = handler; c->ctx = ctx;
        }
        if (!c || pthread_create(&th, NULL, conn_main, c) != 0) {
            free(c);
            release_slot(slot);
            close(fd);
            continue;
        }
        pthread_detach(th);
    }
}
