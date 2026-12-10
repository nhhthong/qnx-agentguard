/* SPDX-License-Identifier: MIT */
/* cpu_hog: CPU load for the latency benchmarks (docs/SPEC.md, bench R2/R3).
 * Starts N threads at SCHED_FIFO priority P; each spins for B ms then sleeps S ms, forever.
 * Usage: cpu_hog [-n threads] [-p prio] [-b busy_ms] [-s sleep_ms]   (spec run: -n 2 -p 50 -b 45 -s 5) */
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static long busy_ms = 45, sleep_ms = 5;

static long long now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

static void *hog(void *arg)
{
    int policy;
    struct sched_param sp;
    pthread_getschedparam(pthread_self(), &policy, &sp);
    printf("cpu_hog: thread %ld policy=%s prio=%d\n", (long)(intptr_t)arg,
           policy == SCHED_FIFO ? "FIFO" : "other", sp.sched_priority);
    fflush(stdout);
    struct timespec rest = { sleep_ms / 1000, (sleep_ms % 1000) * 1000000L };
    for (;;) {
        long long end = now_ns() + busy_ms * 1000000LL;
        while (now_ns() < end)
            ;
        if (sleep_ms > 0)
            nanosleep(&rest, NULL);
    }
    return NULL;
}

static long arg_long(const char *s, long lo, long hi)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "cpu_hog: bad value '%s' (%ld..%ld)\n", s, lo, hi);
        exit(2);
    }
    return v;
}

int main(int argc, char **argv)
{
    long n = 2, prio = 50;
    int c;
    while ((c = getopt(argc, argv, "n:p:b:s:")) != -1) {
        switch (c) {
        case 'n': n = arg_long(optarg, 1, 64); break;
        case 'p': prio = arg_long(optarg, 1, 255); break; /* verify on QNX: FIFO range 1..255, root needed above 63 */
        case 'b': busy_ms = arg_long(optarg, 0, 60000); break;
        case 's': sleep_ms = arg_long(optarg, 0, 60000); break;
        default:
            fprintf(stderr, "usage: cpu_hog [-n threads] [-p prio] [-b busy_ms] [-s sleep_ms]\n");
            return 2;
        }
    }

    pthread_attr_t attr;
    struct sched_param sp = { .sched_priority = (int)prio };
    pthread_attr_init(&attr);
    pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED);
    pthread_attr_setschedpolicy(&attr, SCHED_FIFO);   /* verify on QNX: explicit FIFO for threads started as root */
    pthread_attr_setschedparam(&attr, &sp);

    for (long i = 0; i < n; i++) {
        pthread_t t;
        int rc = pthread_create(&t, &attr, hog, (void *)(intptr_t)i);
        if (rc != 0) {
            fprintf(stderr, "cpu_hog: pthread_create(SCHED_FIFO %ld): %s\n", prio, strerror(rc));
            return 1;
        }
    }
    printf("cpu_hog: %ld threads, FIFO %ld, busy %ld ms, sleep %ld ms\n", n, prio, busy_ms, sleep_ms);
    fflush(stdout);
    pause();
    return 0;
}
