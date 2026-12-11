/* SPDX-License-Identifier: MIT */
#include "latency.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "agentguard_proto.h"

void latency_reset(latency_t *l)
{
    memset(l, 0, sizeof *l);
}

void latency_add(latency_t *l, uint32_t lateness_us)
{
    uint32_t i = lateness_us / AG_LAT_BUCKET_US;
    l->hist[i < AG_LAT_BUCKETS ? i : AG_LAT_BUCKETS]++;
    l->count++;
    if (lateness_us > l->max_us)
        l->max_us = lateness_us;
    if (lateness_us > AG_DEADLINE_MISS_US)
        l->misses++;
}

uint32_t latency_percentile(const latency_t *l, double p)
{
    if (l->count == 0)
        return 0;
    uint64_t need = (uint64_t)ceil(p * (double)l->count);
    if (need == 0)
        need = 1;
    uint64_t cum = 0;
    for (uint32_t i = 0; i < AG_LAT_BUCKETS; i++) {
        cum += l->hist[i];
        if (cum >= need) {
            uint32_t upper = (i + 1) * AG_LAT_BUCKET_US;
            return upper < l->max_us ? upper : l->max_us;
        }
    }
    return l->max_us;
}

void latency_summary(const latency_t *l, char *buf, size_t len)
{
    snprintf(buf, len, "ticks=%llu p50_us=%u p99_us=%u max_us=%u misses=%u",
             (unsigned long long)l->count, latency_percentile(l, 0.50),
             latency_percentile(l, 0.99), l->max_us, l->misses);
}

uint64_t latency_tick_late(uint64_t *base, uint64_t *k, uint64_t period, uint64_t now)
{
    uint64_t due = *base + ++*k * period;
    uint64_t late = now > due ? now - due : 0;
    if (late > 10 * period) {
        *base = now;
        *k = 0;
    }
    return late;
}
