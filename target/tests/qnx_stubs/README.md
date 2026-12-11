# QNX stub headers

Declarations only, for `make qnx-check` (`gcc -fsyntax-only -D__QNX__`) on Linux, where QNX SDP is not installed. Only `qnx-check` puts this directory on the include path; host builds and `make qnx` (qcc, real headers) never do.

- Declare only what `target/qnx/*.c` calls; no bodies, nothing is linked.
- Shape follows the QNX SDP 8.0 documentation; constant values are placeholders. The real headers win. Each QNX-specific call site carries `/* verify on QNX */` until a qcc build confirms it.
- POSIX headers (pthread, sched, time, signal, sockets) come from the host system, not from here.
- A misspelled QNX call fails `qnx-check` (`-Werror=implicit-function-declaration`).

| Stub | Used by `safety_ctrl.c` for |
|---|---|
| `grp.h` | `setgroups` (glibc hides it in strict POSIX mode) |
| `devctl.h` | `__DIOT`/`__DIOF`/`__DIOTF`/`__DION`, `_DCMD_MISC` (via `include/agentguard_proto.h`), `_DEVCTL_DATA` |
| `sys/neutrino.h` | `ChannelCreate`, `ConnectAttach`, `MsgReceivePulse`, `MsgReply`, `ClockCycles`, `struct _pulse`, `struct _msg_info` |
| `sys/netmgr.h` | `ND_LOCAL_NODE` |
| `sys/siginfo.h` | `SIGEV_PULSE_INIT` (mapped to a declared function: the host `struct sigevent` lacks the QNX fields) |
| `sys/syspage.h` | `SYSPAGE_ENTRY(qtime)->cycles_per_sec` |
| `sys/iomsg.h` | `io_devctl_t`, `io_read_t`, `_IO_FLAG_WR`, `_IO_XTYPE_*` |
| `sys/resmgr.h` | `resmgr_context_t`, `resmgr_attr_t`, function tables, `resmgr_attach`, `_RESMGR_*` |
| `sys/iofunc.h` | `iofunc_attr_t`, `iofunc_ocb_t`, `iofunc_func_init`, `iofunc_attr_init`, `iofunc_devctl_default`, `iofunc_read_verify` |
| `sys/dispatch.h` | `dispatch_create_channel`, `dispatch_context_alloc`, `dispatch_block`, `dispatch_handler` |
| `sys/procmgr.h` | `procmgr_ability`, `PROCMGR_ADN_*`, `PROCMGR_AOP_*`, `PROCMGR_AID_*` |
| `sys/slog2.h` | `slog2_register`, `slog2f`, `SLOG2_*` |
