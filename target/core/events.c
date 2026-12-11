/* SPDX-License-Identifier: MIT */
#include "events.h"

#include <stdio.h>
#include <string.h>

void events_init(events_t *ev)
{
    memset(ev, 0, sizeof *ev);
    pthread_mutex_init(&ev->mu, NULL);
}

void events_add(events_t *ev, uint64_t now_ms, const char *kind, const char *detail)
{
    pthread_mutex_lock(&ev->mu);
    ag_event_t *e = &ev->e[ev->next];
    e->ms = now_ms;
    snprintf(e->kind, sizeof e->kind, "%s", kind);
    snprintf(e->detail, sizeof e->detail, "%s", detail ? detail : "");
    ev->next = (ev->next + 1) % AG_EVENTS_CAP;
    if (ev->count < AG_EVENTS_CAP)
        ev->count++;
    pthread_mutex_unlock(&ev->mu);
}

size_t events_newest(events_t *ev, size_t n, ag_event_t *out)
{
    pthread_mutex_lock(&ev->mu);
    if (n > ev->count)
        n = ev->count;
    size_t first = (ev->next + AG_EVENTS_CAP - n) % AG_EVENTS_CAP;
    for (size_t i = 0; i < n; i++)
        out[i] = ev->e[(first + i) % AG_EVENTS_CAP];
    pthread_mutex_unlock(&ev->mu);
    return n;
}
