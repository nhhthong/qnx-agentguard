# T-3: safety_ctrl for QNX, checked with stub headers

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R1.1, R1.3, R2.3, R3.5, R3.6, R8.2, R10.4
**Blocked by:** T-2, T-5, T-8
**Status:** in-review
**Tracker:** #5
**New infrastructure:** none
**Files:** target/qnx/safety_ctrl.c, target/core/devctl_check.h, target/core/devctl_check.c, target/tests/test_core.c, target/tests/qnx_stubs/, Makefile
**Proof:** `make test` runs the portable devctl validation tests (EBADMSG, EPERM, EINVAL, EBUSY, ENOTTY); `make qnx-check` exits 0 with safety_ctrl.c; every QNX call not compiled by qcc carries `/* verify on QNX */`
**Step:** review
**Base:** 0a25afc
**Baseline:** `make test` green (260 checks, 0 failures; 15 passed); `make qnx-check` ok (cpu_hog.c only)

**What to build:** The trusted controller process for QNX: a 10 ms timer pulse loop at SCHED_FIFO 80 measuring lateness with `ClockCycles()`, a resource manager at `/dev/agentguard/vehicle` (0660 ctrl:agctl) whose devctl handlers check data length and write permission and report the client's priority as `served_prio`, a `read()` that returns one JSON telemetry line, CSV output and an exit summary, and privilege drop (keep priority ability, deny+lock spawn/fork, setgid/setuid) with options `-p -r -t -o -u -g`. It compiles against stubs here; the owner builds it with qcc.

- [x] Timer + pulse + private channel loop; lateness and baseline reset after 10 periods late
- [x] resmgr: devctl DRIVE/ESTOP/SCENARIO/TELEM/RESET with EPERM, EBADMSG, EINVAL, EBUSY, ENOTTY as specified; `served_prio` = client priority
- [x] `io_read` builds the JSON line, honours offset, replies with `MsgReply` + `_RESMGR_NOREPLY`
- [x] PID file, ability changes, uid/gid drop with warning on failure; slog2 logging of ESTOP with reason and client priority
- [x] devctl request validation (length, write permission, range, standstill for RESET, unknown command) is a portable function in `target/core`, unit-tested; the QNX handler only maps it
- [x] `io_read` reuses the telemetry JSON builder from T-5

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a wrong errno or a missing write-permission check is silent until an attack probe on QNX reads it; Undone by revert: yes; Contained: no, agentd (T-7) and the attack probes rely on these errnos)
Seams:
- `devctl_check` and `devctl_run` in `target/core/devctl_check.h` (portable, gcc)
- `make qnx-check`: `safety_ctrl.c` against declaration stubs in `target/tests/qnx_stubs/`
Baseline: `make test` green at Base (260 checks, 0 failures; 15 passed)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| unknown command -> ENOTTY (before any other check) | unit | `test_devctl_check` | SPEC "Lệnh khác trả ENOTTY" |
| DRIVE/ESTOP/SCENARIO/RESET on a read-only open -> EPERM; TELEM allowed read-only | unit | `test_devctl_check` | SPEC devctl table, column "Quyền" + "EPERM nếu mở chỉ đọc" |
| DRIVE/ESTOP/SCENARIO with fewer bytes than the struct -> EBADMSG | unit | `test_devctl_check` | SPEC "EBADMSG nếu thiếu dữ liệu" |
| TELEM with a reply buffer smaller than `ag_telem_t` -> EINVAL | unit | `test_devctl_check` | SPEC "EINVAL nếu buffer nhỏ" |
| SCENARIO kind not 0/1, obstacle distance outside 0..1000 or NaN -> EINVAL | unit | `test_devctl_check` | ticket "range"; 0..1000 from the TCP SCENARIO rule |
| tick lateness: due time base + k*period, early counts 0, baseline reset only above 10 periods late | unit | `test_tick_late` | SPEC "Đo trễ" ("Trễ vượt 10 chu kỳ thì đặt lại mốc") |
| RESET while moving -> EBUSY, at standstill -> 0 | unit | `test_devctl_run` (real controller) | SPEC "EBUSY nếu xe còn chạy" |
| DRIVE applies through the controller, reply carries clamped values and `served_prio` = caller priority; TELEM fills `ag_telem_t` | unit | `test_devctl_run` | SPEC "served_prio = ctp->info.priority" |
| `safety_ctrl.c` compiles with `-Werror=implicit-function-declaration` | build | `make qnx-check` | SPEC tier 3 |
| a misspelled QNX call fails `qnx-check` | build | one-off run, then undone | ticket proof line |

Not applicable:
- running the QNX handler, timer/pulse loop, resmgr, privilege drop and slog2: no QNX target or qcc in this container; every such call carries `/* verify on QNX */` and is checked by the owner (`make qnx`, `test-target.sh`)
- performance/latency: measured on QNX only (tier 4)

## Result

Goal: the QNX controller process `safety_ctrl`, built here only against stubs, with its devctl rules in portable, tested C.

Changed:
- `target/core/devctl_check.{h,c}` (new): `devctl_check` validates cmd, write access, input length, reply size and SCENARIO range and returns 0 or an errno; `devctl_run` validates and calls `controller_*`, RESET while moving -> EBUSY. The QNX handler only maps its message onto `devctl_run`.
- `target/core/latency.{h,c}`: `latency_tick_late` (lateness of tick k vs base + k*period, baseline reset above 10 periods), so the loop's arithmetic is tested on Linux. Outside the ticket's file list; added for testability.
- `target/qnx/safety_ctrl.c` (new): private-channel timer pulse loop at FIFO/RR `-p` with `ClockCycles()` lateness; resmgr at `/dev/agentguard/vehicle` (`S_IFCHR | 0660`, owner `-u`, group `-g`), `io_devctl` with `served_prio = ctp->info.priority`, `io_read` returns one JSON line from `proto_telem_json`, honours `ocb->offset`, replies with `MsgReply` + `_RESMGR_NOREPLY`; PID file; `procmgr_ability` (allow PRIORITY non-root, deny+lock SPAWN and FORK for root and non-root), `setgid` + `setuid`, warnings on failure; slog2 buffer set `safety_ctrl`, ESTOP logged with reason and client priority; `-o` CSV `tick,lateness_us` written at exit, summary line from `latency_summary`.
- `target/tests/qnx_stubs/` : 11 declaration-only stub headers + README table.
- `Makefile`: `devctl_check.c` in `CORE_SRC`; `qnx-check` adds `-D_XOPEN_SOURCE=700` (glibc hides `S_IFCHR` under plain POSIX); `qnx` builds `safety_ctrl` with qcc, `-D_QNX_SOURCE -lslog2 -lm`.
- `target/tests/test_core.c`: `test_devctl_check`, `test_devctl_run`, `test_tick_late` at the end.

Proof:
- `make test` after merging main (T-6) -> `389 checks, 0 failures`, `18 passed`.
- `make qnx-check` -> exit 0, no warnings, with `cpu_hog.c safety_ctrl.c`.
- Misspelling `iofunc_devctl_default` as `iofunc_devctl_defualt` -> `error: implicit declaration of function 'iofunc_devctl_defualt' [-Werror=implicit-function-declaration]`, `make: *** [Makefile:45: qnx-check] Error 1`; undone, exit 0 again.
- `devctl_check.c` + core with `-D__QNX__ -Werror` against the stub `<devctl.h>` (encoded DCMD case labels) -> clean.
- `scripts/check-secrets.sh` -> clean.
- TSan test_core: 311/0; 2 races reported, both inside the existing `test_keepalive` fake (`ka_drive` counter, T-10 test code), none in this ticket's code.
- Not run: anything on QNX. `make qnx` needs qcc (not in this container).

Verdict: VERIFIED for the portable part and the stub compile; the QNX behaviour is UNVERIFIED until the owner runs `make qnx` and `test-target.sh`.

ASK: errno order when several apply? -> ENOTTY, EPERM, EBADMSG, EINVAL (unknown command first; a read-only client learns nothing about lengths).
ASK: range checks on DRIVE? -> none: the spec turns NaN/inf into 0 and clamps; rejecting would bypass the envelope's clamp counting.
ASK: SCENARIO out of range? -> EINVAL for kind not 0/1 and obstacle distance outside 0..1000 or NaN (same bounds as TCP SCENARIO); distance ignored for clear.
ASK: ESTOP reason without terminator or with odd characters? -> never rejected (an emergency stop must not fail on its label); truncated to 31 bytes.
ASK: DRIVE reply buffer smaller than `ag_drive_t`? -> EINVAL, like TELEM.
ASK: `keepalive` field in the `read()` line? -> removed: safety_ctrl does not know agentd's keepalive state.
ASK: `read()` at offset > 0 -> EOF. The line is rebuilt on every call, so serving the tail at offset > 0 mixed two snapshots (review found `,"control_prio":0}` printed after the first line). Now: offset 0 gets the line cut to the buffer, then EOF.
ASK: default uid/gid without `-u/-g`? -> 1000/1100 (spec's ctrl:agctl).
ASK: CSV header? -> yes, `tick,lateness_us`, ticks numbered from 1.
ASK: PID file write fails? -> warning, keep running (like the privilege drop).
ASK: deny SPAWN/FORK for root as well? -> yes, both domains, so a failed `setuid` still leaves them locked.
ASK: lateness of exactly 10 periods? -> keeps the baseline; reset only when strictly above ("vượt").

Review (review-code, tier full): Standards, Spec, Adversary (ASan/UBSan fuzz of `devctl_check`/`devctl_run`: all commands 0..0x1003F, lengths 0..sizeof+8, NaN/inf floats, 31/32/64-byte reasons, RESET at 0.05 +- 1 ulp; TSan with 4 client threads; `latency_tick_late` boundaries).
- Fixed: `io_read` mixed two snapshots at offset > 0 (reproduced with the real `proto_telem_json`: second read printed `,"control_prio":0}`); offset > 0 is now EOF.
- Fixed: the ESTOP reason is logged raw, so a direct devctl caller could inject control bytes into slog2; non-printable bytes become `?`.
- Fixed: `msg->i.nbytes >= 0` (always true if unsigned) removed.
- Kept: root's supplementary groups are not cleared (no `setgroups` in the spec); owner decides.
- Kept: DRIVE with a reply buffer below `sizeof(ag_drive_t)` gets EINVAL (the spec lists EPERM and EBADMSG only).
- Kept: TELEM and `read()` report `served_prio` of the last mutating command, not the caller's; `controller_telem` does not set it.
- Kept: `dispatch_block` failure other than EINTR logs and loops; if `realloc` of the CSV fails, samples are dropped silently; several QNX-only fields (`timer_settime`, `resmgr_attr_t` fields, `msg->o.ret_val`) sit next to, not on, a marker line.
- Fixed (test): `test_keepalive` (T-10) asserted `n0 == 1` right after the first DRIVE; the 20 ms resend could run first under load. Now `>= 1`.

Review notes: the timer and channel are created as root before the drop (R12.5); the dispatch thread starts after the drop. Supplementary groups of root are not cleared (`setgroups` is not in the spec) - owner may want it.

Verify on QNX (owner, first qcc build; `target/qnx/safety_ctrl.c` unless noted; line numbers are from before the review fixes, `grep -n "verify on QNX"` finds each spot):
- :20 `<sys/iofunc.h>` before `<sys/dispatch.h>` makes `RESMGR_OCB_T` = `iofunc_ocb_t` (handlers read `ocb->ioflag`, `ocb->offset`).
- :68, :80 `slog2f` signature; `slog2_buffer_set_config_t` field names; `slog2_register` returns 0/-1; check `slog2info` shows buffer set `safety_ctrl` and the ESTOP line.
- :90 `iofunc_devctl_default` returns `_RESMGR_DEFAULT` for our commands.
- :96 `ctp->info.msglen` = bytes received incl. header (R12.2); a short DRIVE gives EBADMSG.
- :101 `_DEVCTL_DATA(msg->i)` / `(msg->o)` layout; DRIVE reply carries applied values.
- :102 `_IO_FLAG_WR` in `ocb->ioflag`; `O_RDONLY` open -> EPERM.
- :103 `ctp->info.priority` is the client's priority (agentd at 10 -> `served_prio` 10).
- :114 returning an errno from a handler replies with that error to `devctl()`.
- :121 `_RESMGR_PTR` reply with header + data.
- :126, :129 `iofunc_read_verify`, `_IO_XTYPE_MASK/_IO_XTYPE_NONE`.
- :155-158 `MsgReply` + `_RESMGR_NOREPLY`; `cat /dev/agentguard/vehicle` prints one line and ends.
- :165, :172, :183, :193, :196, :200, :205 dispatch/resmgr API (SDP 8.0 `dispatch_create_channel(-1, 0)`, `iofunc_func_init`, `iofunc_attr_init`, `resmgr_attach` args, `_FTYPE_ANY`, `dispatch_context_alloc/block/handler`); `ls -l` shows `crw-rw---- 1000 1100`.
- :225 `procmgr_ability` ability names (R12.1), plain `PROCMGR_AID_EOL` as terminator, return EOK/errno; after start `pidin` shows uid 1000 gid 1100 and spawn denied.
- :261, :282 FIFO range 1..255 and root needed above 63 for `pthread_setschedparam`.
- :290, :292 `ChannelCreate(_NTO_CHF_PRIVATE)`, `ConnectAttach(..., _NTO_SIDE_CHANNEL, 0)`.
- :298, :300 `SIGEV_PULSE_INIT` + `timer_create(CLOCK_MONOTONIC)` with a pulse; pulse priority 80 kept after setuid (R12.5).
- :338, :342 `SYSPAGE_ENTRY(qtime)->cycles_per_sec`, `ClockCycles()` monotonic across CPUs.
- :352 `MsgReceivePulse` returns -1/EINTR on SIGINT/SIGTERM so the summary and CSV get written.
- `Makefile:58` `-D_QNX_SOURCE` under `-std=c11` exposes the QNX declarations; link `-lslog2`.
- `include/agentguard_proto.h:51` `__DIO*` macros and `_DCMD_MISC` (stub values are placeholders).

Applied: test-plan, test-tdd, review-code.
