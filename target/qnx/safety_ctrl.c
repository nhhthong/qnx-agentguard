/* SPDX-License-Identifier: MIT */
/* safety_ctrl: the trusted controller on QNX (docs/SPEC.md, "safety_ctrl").
 * A 10 ms timer pulse drives controller_tick at SCHED_FIFO 80; a resource manager at
 * /dev/agentguard/vehicle serves devctl (validated by devctl_run) and read() (one JSON line).
 * Usage: safety_ctrl [-p prio] [-t seconds] [-o file.csv] [-u uid] [-g gid]
 * Built only with qcc; on Linux `make qnx-check` compiles it against declaration stubs. */
#include <errno.h>
#include <grp.h>      /* setgroups; verify on QNX */
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <sys/iofunc.h>     /* before dispatch.h: makes RESMGR_OCB_T an iofunc_ocb_t; verify on QNX */
#include <sys/dispatch.h>
#include <sys/neutrino.h>
#include <sys/netmgr.h>
#include <sys/procmgr.h>
#include <sys/siginfo.h>
#include <sys/slog2.h>
#include <sys/syspage.h>

#include "agentguard_proto.h"
#include "cJSON.h"
#include "controller.h"
#include "devctl_check.h"
#include "latency.h"
#include "proto_line.h"

#define PID_FILE   "/data/agentguard/safety_ctrl.pid"
#define PULSE_TICK (_PULSE_CODE_MINAVAIL)
#define CSV_MAX_TICKS 60000u   /* -o without -t: 10 min of samples, 240 KB */

static controller_t          ctl;
static slog2_buffer_t        slog;
static int                   slog_ok;
static volatile sig_atomic_t stop_flag;

static void on_signal(int sig)
{
    (void)sig;
    stop_flag = 1;
}

static uint64_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
}

/* stderr always; slog2 once registered. */
static void logf_(uint8_t sev, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void logf_(uint8_t sev, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    fprintf(stderr, "safety_ctrl: %s\n", buf);
    if (slog_ok)
        slog2f(slog, 0, sev, "%s", buf);   /* verify on QNX: slog2f(buffer, code, severity, fmt, ...) */
}

static void slog_init(void)
{
    slog2_buffer_set_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    cfg.num_buffers = 1;
    cfg.buffer_set_name = "safety_ctrl";
    cfg.verbosity_level = SLOG2_INFO;
    cfg.buffer_config[0].buffer_name = "safety_ctrl";
    cfg.buffer_config[0].num_pages = 4;
    /* verify on QNX: slog2_buffer_set_config_t fields, slog2_register returns 0 or -1 */
    slog_ok = slog2_register(&cfg, &slog, 0) == 0;
    if (!slog_ok)
        fprintf(stderr, "safety_ctrl: warning: slog2_register: %s\n", strerror(errno));
}

/* ---- resource manager ---------------------------------------------------------------------- */

static int io_devctl(resmgr_context_t *ctp, io_devctl_t *msg, RESMGR_OCB_T *ocb)
{
    int rc = iofunc_devctl_default(ctp, msg, ocb);        /* verify on QNX: generic DCMD_ALL_* */
    if (rc != _RESMGR_DEFAULT)
        return rc;

    unsigned cmd = (unsigned)msg->i.dcmd;
    size_t cap = msg->i.nbytes > 0 ? (size_t)msg->i.nbytes : 0;
    /* Bytes of data actually received after the header (R12.2: ctp->info.msglen); verify on QNX */
    long got = (long)ctp->info.msglen - (long)sizeof msg->i;
    size_t in_len = got > 0 ? (size_t)got : 0;
    if (in_len > cap)
        in_len = cap;
    void *data = _DEVCTL_DATA(msg->i);                    /* verify on QNX */
    int writable = (ocb->ioflag & _IO_FLAG_WR) != 0;      /* verify on QNX */
    int32_t prio = ctp->info.priority;                    /* client prio via inheritance; verify on QNX */

    char reason[sizeof(ag_estop_t)] = "";
    if (cmd == DCMD_AG_ESTOP && in_len >= sizeof(ag_estop_t))
        snprintf(reason, sizeof reason, "%.*s", (int)sizeof reason - 1,
                 ((const ag_estop_t *)data)->reason);
    for (char *q = reason; *q; q++)                       /* a direct devctl caller bypasses agentd's check */
        if ((unsigned char)*q < 0x20 || (unsigned char)*q > 0x7e)
            *q = '?';

    size_t out_len = 0;
    rc = devctl_run(&ctl, now_ms(), cmd, writable, data, in_len, _DEVCTL_DATA(msg->o), cap,
                    prio, &out_len);
    if (rc != 0)
        return rc;                                        /* errno reply; verify on QNX */
    if (cmd == DCMD_AG_ESTOP)
        logf_(SLOG2_WARNING, "ESTOP reason=%s client_prio=%d", reason, (int)prio);

    memset(&msg->o, 0, sizeof msg->o);                    /* header only; reply data follows it */
    msg->o.ret_val = 0;
    msg->o.nbytes = (int32_t)out_len;
    return _RESMGR_PTR(ctp, &msg->o, sizeof msg->o + out_len);   /* verify on QNX */
}

static int io_read(resmgr_context_t *ctp, io_read_t *msg, RESMGR_OCB_T *ocb)
{
    int rc = iofunc_read_verify(ctp, msg, ocb, NULL);     /* verify on QNX */
    if (rc != 0)
        return rc;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE) /* verify on QNX */
        return ENOSYS;

    ag_telem_t t;
    controller_telem(&ctl, now_ms(), &t);
    cJSON *o = cJSON_CreateObject();
    if (!o)
        return ENOMEM;
    proto_telem_json(&t, 0, o);
    cJSON_DeleteItemFromObject(o, "keepalive");           /* agentd's state, unknown here */
    char *s = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    if (!s)
        return ENOMEM;
    char line[512];
    int len = snprintf(line, sizeof line, "%s\n", s);
    free(s);
    if (len < 0 || (size_t)len >= sizeof line)
        return EOVERFLOW;

    /* One snapshot per open: the line is rebuilt on every call, so a second read at offset > 0 would
     * return the tail of a different line. Offset 0 gets the line (cut to the buffer), then EOF. */
    size_t n = 0;
    if (ocb->offset == 0) {
        n = (size_t)len;
        if (n > (size_t)msg->i.nbytes)                    /* nbytes is unsigned; verify on QNX */
            n = (size_t)msg->i.nbytes;
    }
    /* Reply from our buffer, not an iov into the stack after return. verify on QNX */
    MsgReply(ctp->rcvid, (long)n, line, n);
    ocb->offset += (off_t)n;
    return _RESMGR_NOREPLY;                               /* verify on QNX */
}

static void *dispatch_loop(void *arg)
{
    dispatch_context_t *ctp = arg;
    for (;;) {
        dispatch_context_t *c = dispatch_block(ctp);      /* verify on QNX */
        if (c == NULL) {
            if (errno != EINTR)
                logf_(SLOG2_ERROR, "dispatch_block: %s", strerror(errno));
            continue;
        }
        ctp = c;
        dispatch_handler(ctp);                            /* verify on QNX */
    }
    return NULL;
}

static dispatch_context_t *resmgr_start(uid_t uid, gid_t gid)
{
    static resmgr_connect_funcs_t cf;
    static resmgr_io_funcs_t      io;
    static iofunc_attr_t          attr;

    dispatch_t *dpp = dispatch_create_channel(-1, 0);     /* verify on QNX: SDP 8.0 signature */
    if (!dpp) {
        logf_(SLOG2_ERROR, "dispatch_create_channel: %s", strerror(errno));
        return NULL;
    }
    resmgr_attr_t ra;
    memset(&ra, 0, sizeof ra);
    ra.nparts_max = 1;
    ra.msg_max_size = 2048;   /* > io_devctl_t + ag_telem_t, so msglen covers a whole request */

    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &cf, _RESMGR_IO_NFUNCS, &io);   /* verify on QNX */
    io.devctl = io_devctl;
    io.read = io_read;
    iofunc_attr_init(&attr, S_IFCHR | 0660, NULL, NULL);  /* verify on QNX */
    attr.uid = uid;
    attr.gid = gid;

    /* verify on QNX: resmgr_attach argument order and _FTYPE_ANY */
    if (resmgr_attach(dpp, &ra, AG_VEHICLE_PATH, _FTYPE_ANY, 0, &cf, &io, &attr) == -1) {
        logf_(SLOG2_ERROR, "resmgr_attach %s: %s", AG_VEHICLE_PATH, strerror(errno));
        return NULL;
    }
    dispatch_context_t *ctp = dispatch_context_alloc(dpp);   /* verify on QNX */
    if (!ctp)
        logf_(SLOG2_ERROR, "dispatch_context_alloc: %s", strerror(errno));
    return ctp;
}

/* ---- privileges ---------------------------------------------------------------------------- */

static void write_pid_file(void)
{
    FILE *f = fopen(PID_FILE, "w");
    if (!f || fprintf(f, "%ld\n", (long)getpid()) < 0 || fclose(f) != 0)
        logf_(SLOG2_WARNING, "warning: cannot write %s: %s", PID_FILE, strerror(errno));
}

/* Keep PRIORITY for the non-root domain (FIFO 80 after setuid), deny+lock SPAWN and FORK,
 * then setgid + setuid. Failures are warnings: the controller keeps running (spec). */
static void drop_privileges(uid_t uid, gid_t gid)
{
    const unsigned both = PROCMGR_ADN_ROOT | PROCMGR_ADN_NONROOT;
    /* verify on QNX (R12.1): ability names, plain PROCMGR_AID_EOL as terminator, returns EOK or errno */
    int rc = procmgr_ability(0,
                             PROCMGR_ADN_NONROOT | PROCMGR_AOP_ALLOW | PROCMGR_AID_PRIORITY,
                             both | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_SPAWN,
                             both | PROCMGR_AOP_DENY | PROCMGR_AOP_LOCK | PROCMGR_AID_FORK,
                             PROCMGR_AID_EOL);
    if (rc != 0)
        logf_(SLOG2_WARNING, "warning: procmgr_ability: %s", strerror(rc));
    /* Root's supplementary groups must not survive the drop. Needs PROCMGR_AID_SETGID (root has it);
     * verify on QNX: setgroups() header (<grp.h> or <unistd.h>) and that a one-entry list is accepted. */
    if (setgroups(1, &gid) != 0)
        logf_(SLOG2_WARNING, "warning: setgroups: %s", strerror(errno));
    if (setgid(gid) != 0)
        logf_(SLOG2_WARNING, "warning: setgid(%ld): %s", (long)gid, strerror(errno));
    if (setuid(uid) != 0)
        logf_(SLOG2_WARNING, "warning: setuid(%ld): %s", (long)uid, strerror(errno));
    logf_(SLOG2_INFO, "running as uid=%ld gid=%ld", (long)getuid(), (long)getgid());
}

/* ---- main ---------------------------------------------------------------------------------- */

static long arg_long(const char *s, long lo, long hi)
{
    char *end;
    long v = strtol(s, &end, 10);
    if (*s == '\0' || *end != '\0' || v < lo || v > hi) {
        fprintf(stderr, "safety_ctrl: bad value '%s' (%ld..%ld)\n", s, lo, hi);
        exit(2);
    }
    return v;
}

int main(int argc, char **argv)
{
    long prio = 80, seconds = 0, uid = 1000, gid = 1100;
    const char *csv_path = NULL;
    int c;
    while ((c = getopt(argc, argv, "p:t:o:u:g:")) != -1) {
        switch (c) {
        case 'p': prio = arg_long(optarg, 1, 255); break;     /* verify on QNX: FIFO range 1..255 */
        case 't': seconds = arg_long(optarg, 0, 86400); break;
        case 'o': csv_path = optarg; break;
        case 'u': uid = arg_long(optarg, 0, 65535); break;
        case 'g': gid = arg_long(optarg, 0, 65535); break;
        default:
            fprintf(stderr, "usage: safety_ctrl [-p prio] [-t seconds] [-o file.csv] "
                            "[-u uid] [-g gid]\n");
            return 2;
        }
    }

    slog_init();
    int rc = controller_init(&ctl, (int32_t)prio);
    if (rc != 0) {
        logf_(SLOG2_ERROR, "controller_init: %s", strerror(rc));
        return 1;
    }

    struct sched_param sp = { .sched_priority = (int)prio };
    rc = pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp);   /* verify on QNX: root above 63 */
    if (rc != 0) {
        logf_(SLOG2_ERROR, "pthread_setschedparam(FIFO %ld): %s", prio, strerror(rc));
        return 1;
    }

    /* Timer pulse on a private channel, created as root (R12.5: priority kept after setuid). */
    int chid = ChannelCreate(_NTO_CHF_PRIVATE);                       /* verify on QNX */
    int coid = chid == -1 ? -1 : ConnectAttach(ND_LOCAL_NODE, 0, chid, _NTO_SIDE_CHANNEL, 0);
    if (coid == -1) {                                                 /* verify on QNX */
        logf_(SLOG2_ERROR, "ChannelCreate/ConnectAttach: %s", strerror(errno));
        return 1;
    }
    struct sigevent ev;
    memset(&ev, 0, sizeof ev);
    SIGEV_PULSE_INIT(&ev, coid, (int)prio, PULSE_TICK, 0);            /* verify on QNX */
    timer_t tid;
    if (timer_create(CLOCK_MONOTONIC, &ev, &tid) == -1) {             /* verify on QNX: pulse event */
        logf_(SLOG2_ERROR, "timer_create: %s", strerror(errno));
        return 1;
    }

    dispatch_context_t *ctp = resmgr_start((uid_t)uid, (gid_t)gid);
    if (!ctp)
        return 1;
    write_pid_file();

    /* -o: the sample buffer is allocated and touched once here, never in the FIFO 80 loop. Without -t
     * it holds CSV_MAX_TICKS; later samples are counted as dropped and reported at exit. */
    FILE *csv = NULL;                     /* opened as root, written at exit */
    uint32_t *samples = NULL;
    size_t nsamples = 0, cap = 0, dropped = 0;
    if (csv_path) {
        csv = fopen(csv_path, "w");
        cap = seconds > 0 ? (size_t)seconds * (1000000u / AG_PERIOD_US) : CSV_MAX_TICKS;
        samples = malloc(cap * sizeof *samples);
        if (!csv || !samples) {
            logf_(SLOG2_ERROR, "-o %s: %s", csv_path, strerror(errno));
            return 1;
        }
        memset(samples, 0, cap * sizeof *samples);   /* fault the pages in now, not in the loop */
    }

    drop_privileges((uid_t)uid, (gid_t)gid);

    pthread_t dt;
    rc = pthread_create(&dt, NULL, dispatch_loop, ctp);   /* one dispatch thread, runs at client prio */
    if (rc != 0) {
        logf_(SLOG2_ERROR, "pthread_create: %s", strerror(rc));
        return 1;
    }

    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;            /* no SA_RESTART: MsgReceivePulse returns EINTR */
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    uint64_t cps = SYSPAGE_ENTRY(qtime)->cycles_per_sec;              /* verify on QNX */
    uint64_t period = cps * AG_PERIOD_US / 1000000u;
    uint64_t limit = seconds > 0 ? (uint64_t)seconds * (1000000u / AG_PERIOD_US) : 0;
    struct itimerspec its = { { 0, AG_PERIOD_US * 1000L }, { 0, AG_PERIOD_US * 1000L } };
    uint64_t base = ClockCycles(), k = 0, ticks = 0;                  /* verify on QNX */
    if (timer_settime(tid, 0, &its, NULL) == -1) {
        logf_(SLOG2_ERROR, "timer_settime: %s", strerror(errno));
        return 1;
    }
    logf_(SLOG2_INFO, "started: FIFO %ld, period %d us, %s",
          prio, AG_PERIOD_US, AG_VEHICLE_PATH);

    while (!stop_flag && (limit == 0 || ticks < limit)) {
        struct _pulse pulse;
        if (MsgReceivePulse(chid, &pulse, sizeof pulse, NULL) == -1) {   /* verify on QNX */
            if (errno != EINTR)
                logf_(SLOG2_ERROR, "MsgReceivePulse: %s", strerror(errno));
            continue;
        }
        if (pulse.code != PULSE_TICK)
            continue;
        uint64_t late = latency_tick_late(&base, &k, period, ClockCycles());
        double us = (double)late * 1e6 / (double)cps;
        uint32_t late_us = us > (double)UINT32_MAX ? UINT32_MAX : (uint32_t)us;
        controller_tick(&ctl, now_ms(), AG_PERIOD_US / 1e6f, late_us);
        ticks++;
        if (csv) {
            if (nsamples < cap)
                samples[nsamples++] = late_us;
            else
                dropped++;                /* only without -t, past CSV_MAX_TICKS */
        }
    }

    if (csv) {
        fprintf(csv, "tick,lateness_us\n");
        for (size_t i = 0; i < nsamples; i++)
            fprintf(csv, "%zu,%u\n", i + 1, samples[i]);
        if (fclose(csv) != 0)
            logf_(SLOG2_WARNING, "warning: writing %s: %s", csv_path, strerror(errno));
    }
    static latency_t lat;
    pthread_mutex_lock(&ctl.mu);
    lat = ctl.lat;
    pthread_mutex_unlock(&ctl.mu);
    char line[160];
    latency_summary(&lat, line, sizeof line);
    if (csv) {
        size_t n = strlen(line);
        snprintf(line + n, sizeof line - n, " csv_dropped=%zu", dropped);
    }
    printf("%s\n", line);
    logf_(SLOG2_INFO, "exit: %s", line);
    return 0;
}
