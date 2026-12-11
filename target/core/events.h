/* SPDX-License-Identifier: MIT */
/* Thread-safe ring of the last 128 security and control events (docs/SPEC.md, "EVENTS"). */
#ifndef AG_EVENTS_H
#define AG_EVENTS_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#define AG_EVENTS_CAP 128

typedef struct {
    uint64_t ms;          /* monotonic ms supplied by the caller */
    char     kind[16];    /* "start", "estop", ... (truncated to fit) */
    char     detail[64];  /* free text (truncated to fit) */
} ag_event_t;

typedef struct {
    pthread_mutex_t mu;
    ag_event_t      e[AG_EVENTS_CAP];
    size_t          next;    /* slot the next event is written to */
    size_t          count;   /* 0 ... AG_EVENTS_CAP */
} events_t;

void events_init(events_t *ev);
/* Appends one event; when the ring is full the oldest is dropped. detail may be NULL. */
void events_add(events_t *ev, uint64_t now_ms, const char *kind, const char *detail);
/* Copies the newest min(n, count) events into out (room for n), oldest first. Returns the count. */
size_t events_newest(events_t *ev, size_t n, ag_event_t *out);

#endif
