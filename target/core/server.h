/* SPDX-License-Identifier: MIT */
/* TCP line server: one thread per connection, at most AG_MAX_CONN, lines up to AG_LINE_MAX bytes. */
#ifndef AG_SERVER_H
#define AG_SERVER_H

#define AG_MAX_CONN 16

/* Returns a malloc'd reply without newline; the server frees it. */
typedef char *(*line_handler_t)(void *ctx, const char *line);

/* Binds bind_addr:port and serves forever. Returns -1 with errno set if it cannot listen. */
int server_run(const char *bind_addr, int port, line_handler_t handler, void *ctx);

#endif
