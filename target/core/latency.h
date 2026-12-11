/* SPDX-License-Identifier: MIT */
/* Tick lateness histogram: 10 us buckets up to 20 ms plus overflow (docs/SPEC.md, "Đo trễ").
 * Not thread-safe; the controller locks around it. */
#ifndef AG_LATENCY_H
#define AG_LATENCY_H

#include <stddef.h>
#include <stdint.h>

#define AG_LAT_BUCKET_US 10
#define AG_LAT_BUCKETS   2000            /* 2000 x 10 us = 20 ms; index AG_LAT_BUCKETS is overflow */

typedef struct {
    uint32_t hist[AG_LAT_BUCKETS + 1];
    uint64_t count;
    uint32_t max_us;
    uint32_t misses;                     /* lateness > AG_DEADLINE_MISS_US */
} latency_t;

void     latency_reset(latency_t *l);
void     latency_add(latency_t *l, uint32_t lateness_us);
/* Smallest bucket whose cumulative count reaches ceil(p*n), as its upper edge capped at max_us;
 * the overflow bucket reports max_us. 0 when empty. */
uint32_t latency_percentile(const latency_t *l, double p);
/* "ticks=<n> p50_us=<> p99_us=<> max_us=<> misses=<>" */
void     latency_summary(const latency_t *l, char *buf, size_t len);
/* Lateness of the next periodic tick, which arrived at `now` (any monotonic unit, e.g. CPU cycles).
 * Tick k is due at *base + k * period; advances *k and returns now - due (0 when early). When the
 * tick is more than 10 periods late, *base becomes now and *k restarts at 0 (spec "Đo trễ"). */
uint64_t latency_tick_late(uint64_t *base, uint64_t *k, uint64_t period, uint64_t now);

#endif
