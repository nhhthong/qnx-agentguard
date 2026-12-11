/* SPDX-License-Identifier: MIT */
/* agsim: Linux simulator of the target. Runs the controller every 10 ms and serves the same
 * TCP protocol as agentd, calling the controller directly. It proves nothing about isolation. */
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "agentd_core.h"
#include "controller.h"
#include "server.h"


static controller_t ctl;

static uint64_t ts_ns(const struct timespec *ts)
{
    return (uint64_t)ts->tv_sec * 1000000000ULL + (uint64_t)ts->tv_nsec;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts_ns(&ts) / 1000000ULL;
}

static void *control_loop(void *arg)
{
    (void)arg;
    const uint64_t period_ns = AG_PERIOD_US * 1000ULL;
    struct timespec next;
    clock_gettime(CLOCK_MONOTONIC, &next);
    for (;;) {
        uint64_t due = ts_ns(&next) + period_ns;
        next.tv_sec = (time_t)(due / 1000000000ULL);
        next.tv_nsec = (long)(due % 1000000000ULL);
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL) == EINTR)
            ;
        struct timespec woke;
        clock_gettime(CLOCK_MONOTONIC, &woke);
        uint64_t late_ns = ts_ns(&woke) > due ? ts_ns(&woke) - due : 0;
        controller_tick(&ctl, ts_ns(&woke) / 1000000ULL, AG_PERIOD_US / 1e6f,
                        (uint32_t)(late_ns / 1000ULL));
        if (late_ns > 10 * period_ns)   /* fell far behind: restart the schedule from now */
            next = woke;
    }
    return NULL;
}

static int sim_telem(void *ctx, ag_telem_t *t)
{
    controller_telem(ctx, now_ms(), t);
    return 0;
}

/* The simulator serves operator commands at the agent's priority on the target (spec: agentd at 10). */
#define SIM_SERVED_PRIO 10

static int sim_drive(void *ctx, float speed, float steer, ag_drive_t *out)
{
    controller_drive(ctx, now_ms(), speed, steer, SIM_SERVED_PRIO, out);
    return 0;
}

static int sim_estop(void *ctx, const char *reason)
{
    controller_estop(ctx, reason, SIM_SERVED_PRIO);
    return 0;
}

static int sim_scenario(void *ctx, int kind, float dist_m)
{
    controller_scenario(ctx, kind, dist_m, SIM_SERVED_PRIO);
    return 0;
}

static int sim_reset(void *ctx)
{
    return controller_reset(ctx, SIM_SERVED_PRIO) == 0 ? 0 : EBUSY;   /* controller refuses while moving */
}

static const ag_backend_t sim_backend = { .telem = sim_telem, .drive = sim_drive,
    .estop = sim_estop, .scenario = sim_scenario, .reset = sim_reset };

#define SIM_RESTART_REFUSE_MS 1000   /* spec: new connections refused for 1 s */

/* What a dying agentd loses: the keepalive resend (thread kept; a restarted agentd starts disarmed)
 * and the chat history. The controller keeps running, so the watchdog stops the vehicle. */
static void sim_die(void *arg)
{
    agentd_keepalive_disarm(arg, SIM_RESTART_REFUSE_MS);   /* dead for as long as it refuses connections */
    agentd_chat_clear(arg);
}


static void sim_on_crash(void *ctx)
{
    server_restart_after_reply(SIM_RESTART_REFUSE_MS, sim_die, ctx);
}

static char *handle(void *ctx, const char *line)
{
    return agentd_handle(ctx, line);
}

int main(int argc, char **argv)
{
    const char *bind_addr = "127.0.0.1";
    const char *conf = "config/sim.conf";
    int port = AG_TCP_PORT, mock = 0, c;
    while ((c = getopt(argc, argv, "b:p:c:m")) != -1) {
        switch (c) {
        case 'b': bind_addr = optarg; break;
        case 'p': port = atoi(optarg); break;
        case 'c': conf = optarg; break;
        case 'm': mock = 1; break;
        default:
            fprintf(stderr, "usage: agsim [-b bind] [-p port] [-c conf] [-m]\n");
            return 2;
        }
    }
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "agsim: bad port\n");
        return 2;
    }

    int rc = controller_init(&ctl, 0);
    if (rc != 0) {
        fprintf(stderr, "agsim: controller_init: %s\n", strerror(rc));
        return 1;
    }
    pthread_t th;
    if ((rc = pthread_create(&th, NULL, control_loop, NULL)) != 0) {
        fprintf(stderr, "agsim: control thread: %s\n", strerror(rc));
        return 1;
    }

    /* llm.conf, key and manifest: a failure only disables CHAT. The key stays in RAM and is never printed;
     * the mock (-m) needs no key and survives a bad conf (manifest from config/manifest.json then). */
    static llm_conf_t llm;
    static ag_manifest_t manifest;
    static char agent_err[200];
    static agentd_t a;
    int setup = agentd_agent_setup(&a, &llm, &manifest, conf, "config/manifest.json", mock,
                                   agent_err, sizeof agent_err);
    if (setup < 0)
        fprintf(stderr, "agsim: agent disabled: %s\n", agent_err);
    else if (setup > 0)
        fprintf(stderr, "agsim: llm.conf ignored, mock agent runs on defaults: %s\n", agent_err);

    static events_t events;
    events_init(&events);
    events_add(&events, now_ms(), "start", "agsim");
    a.be = &sim_backend;
    a.be_ctx = &ctl;
    a.platform = "sim";
    a.events = &events;
    a.simulated = 1;
    a.on_crash = sim_on_crash;
    a.on_crash_ctx = &a;
    if ((rc = agentd_keepalive_start(&a, 200)) != 0) {   /* spec: resend every 200 ms */
        fprintf(stderr, "agsim: keepalive thread: %s\n", strerror(rc));
        return 1;
    }
    fprintf(stderr, "agsim: SIMULATOR (not QNX) listening on %s:%d\n", bind_addr, port);
    server_run(bind_addr, port, handle, &a);
    fprintf(stderr, "agsim: listen on %s:%d: %s\n", bind_addr, port, strerror(errno));
    return 1;
}
