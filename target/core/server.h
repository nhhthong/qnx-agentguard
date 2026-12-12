/* SPDX-License-Identifier: MIT */
/* TCP line server: one thread per connection, at most AG_MAX_CONN, lines up to AG_LINE_MAX bytes.
 * When every slot is taken, one more connection at a time may still send ESTOP (T-24). */
#ifndef AG_SERVER_H
#define AG_SERVER_H

#define AG_MAX_CONN 16

/* Returns a malloc'd reply without newline; the server frees it. */
typedef char *(*line_handler_t)(void *ctx, const char *line);

/* Binds bind_addr:port and serves forever. Returns -1 with errno set if it cannot listen. */
int server_run(const char *bind_addr, int port, line_handler_t handler, void *ctx);

/* Called from a line handler: once the reply to the current line is sent, run die(arg), shut down
 * every open connection (including this one) and refuse new ones for refuse_ms. Models a process that
 * dies and is restarted by a supervisor. Only for the simulator. */
void server_restart_after_reply(unsigned refuse_ms, void (*die)(void *), void *arg);

#endif
