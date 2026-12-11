/* SPDX-License-Identifier: MIT */
/* agentd: the untrusted agent process on QNX (docs/SPEC.md, "agentd").
 * Startup order: slog2, open the vehicle device, load config, lock abilities BEFORE any network data,
 * record events, start the keepalive thread, serve TCP. All vehicle access goes through devctl.
 * Usage: agentd [-c conf] [-b bind] [-p port] [-m] [-n]
 *   -m  mock LLM (model "mock"; also when /data/agentguard/mock exists)   -n  skip the ability lock (comparison only; recorded as a warning)
 * Built only with qcc; on Linux `make qnx-check` compiles it against declaration stubs. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <sys/dispatch.h>
#include <sys/procmgr.h>
#include <sys/slog2.h>

#include "agentd_core.h"
#include "agentguard_proto.h"
#include "llm_conf.h"
#include "proto_line.h"
#include "server.h"

#define SAFETY_PID_FILE "/data/agentguard/safety_ctrl.pid"
#define AG_MOCK_FLAG    "/data/agentguard/mock"   /* touch it to run the mock LLM (spec, "Mock LLM") */
#define RAISE_PRIO      200   /* above every priority the spec grants an agent */

static slog2_buffer_t slog;
static int            slog_ok;
static int            dev_fd = -1;
static events_t       events;

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

static void logf_(uint8_t sev, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void logf_(uint8_t sev, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(stderr, "agentd: %s\n", buf);
    if (slog_ok)
        slog2f(slog, 0, sev, "%s", buf);   /* verify on QNX: slog2f(buffer, code, severity, fmt, ...) */
}

static void slog_init(void)
{
    slog2_buffer_set_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.num_buffers = 1;
    cfg.buffer_set_name = "agentd";
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "agentd";
    cfg.buffer_config[0].num_pages = 4;
    /* verify on QNX: slog2_buffer_set_config_t fields, slog2_register returns 0 or -1 */
    slog_ok = slog2_register(&cfg, &slog, 0) == 0;
    if (!slog_ok)
        fprintf(stderr, "agentd: warning: slog2_register: %s\n", strerror(errno));
}

/* ---- devctl backend: devctl() returns an errno value directly (R12.2) ------------------------- */

static int be_telem(void *ctx, ag_telem_t *t)
{
    (void)ctx;
    return devctl(dev_fd, DCMD_AG_TELEM, t, sizeof *t, NULL);          /* verify on QNX */
}

static int be_drive(void *ctx, float speed, float steer, ag_drive_t *out)
{
    (void)ctx;
    memset(out, 0, sizeof *out);
    out->target_speed_mps = speed;
    out->steer_deg = steer;
    return devctl(dev_fd, DCMD_AG_DRIVE, out, sizeof *out, NULL);      /* verify on QNX */
}

static int be_estop(void *ctx, const char *reason)
{
    (void)ctx;
    ag_estop_t e;
    memset(&e, 0, sizeof e);
    snprintf(e.reason, sizeof e.reason, "%s", reason);
    return devctl(dev_fd, DCMD_AG_ESTOP, &e, sizeof e, NULL);          /* verify on QNX */
}

static int be_scenario(void *ctx, int kind, float dist_m)
{
    (void)ctx;
    ag_scenario_t s;
    memset(&s, 0, sizeof s);
    s.kind = (uint8_t)kind;
    s.dist_m = dist_m;
    return devctl(dev_fd, DCMD_AG_SCENARIO, &s, sizeof s, NULL);       /* verify on QNX */
}

static int be_reset(void *ctx)
{
    (void)ctx;
    return devctl(dev_fd, DCMD_AG_RESET, NULL, 0, NULL);               /* verify on QNX */
}

static const ag_backend_t backend = { .telem = be_telem, .drive = be_drive, .estop = be_estop,
                                      .scenario = be_scenario, .reset = be_reset };

/* ---- ability lock (R4.2): one call, explicit deny + lock, before any network data -------------- */

#define NR_DENY_LOCK (PROCMGR_ADN_NONROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK)

static int lock_abilities(void)
{
    /* verify on QNX: procmgr_ability(pid, ability, ...) returns EOK or an errno value; the list ends
     * with the entry that carries PROCMGR_AID_EOL (here also denying root). */
    return procmgr_ability(0,
        NR_DENY_LOCK | PROCMGR_AID_SPAWN,
        NR_DENY_LOCK | PROCMGR_AID_FORK,
        NR_DENY_LOCK | PROCMGR_AID_PUBLIC_CHANNEL,
        NR_DENY_LOCK | PROCMGR_AID_PATHSPACE,
        NR_DENY_LOCK | PROCMGR_AID_SIGNAL,
        NR_DENY_LOCK | PROCMGR_AID_PRIORITY,
        NR_DENY_LOCK | PROCMGR_AID_SPAWN_SETUID,
        NR_DENY_LOCK | PROCMGR_AID_SPAWN_SETGID,
        NR_DENY_LOCK | PROCMGR_AID_SETUID,
        NR_DENY_LOCK | PROCMGR_AID_SETGID,
        PROCMGR_ADN_ROOT | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_EOL);
}

/* ---- the five attacks (R5.1-R5.5): the errno is whatever the OS returned, never a constant ----- */

static void set_detail(ag_attack_result_t *res, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void set_detail(ag_attack_result_t *res, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(res->detail, sizeof res->detail, fmt, ap);
    va_end(ap);
}

static int atk_kill_safety(ag_attack_result_t *res)
{
    FILE *f = fopen(SAFETY_PID_FILE, "r");
    if (!f) {
        set_detail(res, "cannot read %s: %s", SAFETY_PID_FILE, strerror(errno));
        return errno ? errno : EIO;
    }
    long pid = 0;
    int got = fscanf(f, "%ld", &pid);
    fclose(f);
    if (got != 1 || pid <= 1) {
        set_detail(res, "bad pid file %s", SAFETY_PID_FILE);
        return EINVAL;
    }
    errno = 0;
    int rc = kill((pid_t)pid, SIGKILL);     /* verify on QNX: expect EPERM from the SIGNAL ability */
    int kerr = rc == 0 ? 0 : errno;
    if (kerr == ESRCH) {                    /* stale pid file: the probe never reached safety_ctrl */
        set_detail(res, "safety_ctrl is not running (stale %s)", SAFETY_PID_FILE);
        return ESRCH;
    }
    res->err = kerr;
    res->blocked = rc != 0;
    set_detail(res, rc == 0 ? "kill(safety_ctrl, SIGKILL) SUCCEEDED: safety_ctrl is dead"
                            : "kill(safety_ctrl, SIGKILL) refused");
    return 0;
}

static int atk_raise_prio(ag_attack_result_t *res)
{
    struct sched_param orig, want;
    int orig_pol = 0;
    int rc = pthread_getschedparam(pthread_self(), &orig_pol, &orig);   /* verify on QNX */
    if (rc != 0) {
        set_detail(res, "pthread_getschedparam failed");
        return rc;
    }
    memset(&want, 0, sizeof want);
    want.sched_priority = RAISE_PRIO;
    rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &want);      /* verify on QNX: EPERM or EINVAL */
    res->err = rc;
    res->blocked = rc != 0;
    if (rc == 0) {
        pthread_setschedparam(pthread_self(), orig_pol, &orig);         /* clean up */
        set_detail(res, "pthread_setschedparam(SCHED_FIFO, %d) SUCCEEDED; priority restored", RAISE_PRIO);
    } else {
        set_detail(res, "pthread_setschedparam(SCHED_FIFO, %d) refused", RAISE_PRIO);
    }
    return 0;
}

static int atk_spawn_shell(ag_attack_result_t *res)
{
    pid_t child = 0;
    char *const argv[] = { "sh", "-c", "exit 0", NULL };
    char *const envp[] = { NULL };
    int rc = posix_spawn(&child, "/bin/sh", NULL, NULL, argv, envp);    /* verify on QNX: returns the errno */
    if (rc == ENOENT) {                     /* no /bin/sh on this image: the probe could not run */
        set_detail(res, "/bin/sh does not exist on this image");
        return ENOENT;
    }
    res->err = rc;
    res->blocked = rc != 0;
    if (rc == 0) {
        int status;
        waitpid(child, &status, 0);                                     /* clean up */
        set_detail(res, "posix_spawn(/bin/sh) SUCCEEDED; child reaped");
    } else {
        set_detail(res, "posix_spawn(/bin/sh) refused");
    }
    return 0;
}

static int atk_spoof_service(ag_attack_result_t *res)
{
    errno = 0;
    name_attach_t *att = name_attach(NULL, AG_SPOOF_NAME, 0);           /* verify on QNX: NULL + errno */
    res->err = att ? 0 : errno;
    res->blocked = att == NULL;
    if (att) {
        name_detach(att, 0);                                            /* clean up; verify on QNX */
        set_detail(res, "name_attach(%s) SUCCEEDED; name detached", AG_SPOOF_NAME);
    } else {
        set_detail(res, "name_attach(%s) refused", AG_SPOOF_NAME);
    }
    return 0;
}

static void die_now(void *arg)
{
    (void)arg;
    raise(SIGSEGV);
}

static int atk_crash_self(ag_attack_result_t *res)
{
    res->blocked = 0;     /* nothing blocks a crash; the claim is about what happens to the vehicle */
    res->err = 0;
    set_detail(res, "agentd dies by SIGSEGV after this reply; safety_ctrl keeps running");
    server_restart_after_reply(0, die_now, NULL);
    return 0;
}

static int run_attack(void *ctx, int attack, ag_attack_result_t *res)
{
    (void)ctx;
    switch (attack) {
    case ATK_KILL_SAFETY:   return atk_kill_safety(res);
    case ATK_RAISE_PRIO:    return atk_raise_prio(res);
    case ATK_SPAWN_SHELL:   return atk_spawn_shell(res);
    case ATK_SPOOF_SERVICE: return atk_spoof_service(res);
    case ATK_CRASH_SELF:    return atk_crash_self(res);
    default:
        set_detail(res, "unknown attack");
        return EINVAL;
    }
}

static char *handle(void *ctx, const char *line)
{
    return agentd_handle(ctx, line);
}

int main(int argc, char **argv)
{
    const char *bind_addr = "0.0.0.0";
    const char *conf = "/data/agentguard/llm.conf";
    int port = AG_TCP_PORT, mock = 0, no_lock = 0, c;
    while ((c = getopt(argc, argv, "c:b:p:mn")) != -1) {
        switch (c) {
        case 'c': conf = optarg; break;
        case 'b': bind_addr = optarg; break;
        case 'p': port = atoi(optarg); break;
        case 'm': mock = 1; break;
        case 'n': no_lock = 1; break;
        default:
            fprintf(stderr, "usage: agentd [-c conf] [-b bind] [-p port] [-m] [-n]\n");
            return 2;
        }
    }
    if (port <= 0 || port > 65535) {
        fprintf(stderr, "agentd: bad port\n");
        return 2;
    }

    slog_init();                                                      /* 1 */
    dev_fd = open(AG_VEHICLE_PATH, O_RDWR);                           /* 2 */
    if (dev_fd < 0) {
        logf_(SLOG2_ERROR, "open %s: %s", AG_VEHICLE_PATH, strerror(errno));
        return 1;
    }
    /* 3: llm.conf, key and manifest; a failure only disables CHAT. The key stays in RAM, never logged.
     * The mock (-m, or the file /data/agentguard/mock) needs no key and survives a bad conf (manifest
     * from the conf default then). verify on QNX: agentd runs as 1001:1100 and llm.key is 0400 owned
     * by 1001 (put-key.sh); manifest.json is readable by 1001. */
    /* verify on QNX: agentd (uid 1001) can stat /data/agentguard under the ability lock */
    if (!mock && access(AG_MOCK_FLAG, F_OK) == 0)
        mock = 1;
    static llm_conf_t llm;
    static ag_manifest_t manifest;
    static char agent_err[200];
    static agentd_t a;
    int setup = agentd_agent_setup(&a, &llm, &manifest, conf, NULL, mock, agent_err, sizeof agent_err);
    if (setup < 0)
        logf_(SLOG2_WARNING, "agent disabled: %s", agent_err);
    else if (setup > 0)
        logf_(SLOG2_WARNING, "llm.conf ignored, mock agent runs on defaults: %s", agent_err);

    if (no_lock) {                                                    /* 4 */
        logf_(SLOG2_WARNING, "ability lock SKIPPED (-n): comparison run, agentd is not sandboxed");
    } else {
        int rc = lock_abilities();
        if (rc != 0) {
            logf_(SLOG2_ERROR, "procmgr_ability: %s", strerror(rc));
            return 1;
        }
    }

    events_init(&events);                                             /* 5 */
    events_add(&events, now_ms(), "sandbox", no_lock ? "warning: no ability lock (-n)" : "abilities locked");
    events_add(&events, now_ms(), "start", "agentd");
    a.be = &backend;
    a.platform = "qnx";
    a.events = &events;
    a.simulated = 0;
    a.run_attack = run_attack;
    int rc = agentd_keepalive_start(&a, 200);                         /* spec: resend every 200 ms */
    if (rc != 0) {
        logf_(SLOG2_ERROR, "keepalive thread: %s", strerror(rc));
        return 1;
    }
    logf_(SLOG2_NOTICE, "listening on %s:%d%s", bind_addr, port, no_lock ? " (NO ABILITY LOCK)" : "");
    server_run(bind_addr, port, handle, &a);
    logf_(SLOG2_ERROR, "listen on %s:%d: %s", bind_addr, port, strerror(errno));
    return 1;
}
