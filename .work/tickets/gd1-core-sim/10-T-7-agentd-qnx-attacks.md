# T-7: agentd for QNX with ability lock, devctl backend and the 5 real attacks

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R1.4, R4.1, R4.2, R4.9, R5.1, R5.2, R5.3, R5.4, R5.6
**Blocked by:** T-6, T-8
**Status:** in-review
**Tracker:** #9
**New infrastructure:** none
**Files:** target/qnx/agentd.c, target/core/agentd_core.h, target/core/agentd_core.c, target/core/proto_line.h, target/core/proto_line.c, target/tests/test_core.c, target/tests/qnx_stubs/, Makefile
**Proof:** `make qnx-check` exits 0 for all QNX files; `grep -c "verify on QNX" target/qnx/agentd.c` lists the spots handed to the owner; `make test` still green
**Step:** deliver
**Base:** c4460d8
**Baseline:** green (`make test`: 389 checks, 18 passed)

**What to build:** The untrusted agent process for QNX: startup in the spec's order (slog2, open the device O_RDWR or exit 1, config, lock abilities with one explicit deny+lock list before reading any network data, then events and server), a devctl backend for `agentd_core`, options `-c -b -p -m -n`, and the five attack probes run inside agentd reporting the errno, its name and `strerror` measured at run time, cleaning up if one succeeds.

- [x] Ability list exactly as R4.2, ending with the root EOL entry; `-n` skips it and logs a warning event
- [x] kill_safety, raise_prio, spawn_shell, spoof_service, crash_self as R5.1–R5.5; no errno hard-coded
- [x] All three files pass `make qnx-check`; unverified QNX calls marked `/* verify on QNX */`

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a probe that reports `blocked: true` without running, or a hard-coded errno, is silent until the demo; Undone by revert: yes; Contained: no, the reply shape is what host tools and the cockpit read)
Seams: `agentd_handle` with a fake attack hook (`agentd_core.h`), `proto_errno_name` (`proto_line.h`); `target/qnx/agentd.c` only compiles here against stubs (`make qnx-check`)
Baseline: `make test` green at Base (389 checks, 18 passed)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| a real probe reply carries `attack`, `platform`, `blocked`, `errno`, `error`, `strerror`, `detail` from the hook's measured errno, no `simulated` | unit | `test_agentd_attack_real` | SPEC "5 kịch bản tấn công", "errno đo thật" |
| a probe that succeeds reports `blocked: false`; one that could not run is `ok: false` with its reason | unit | `test_agentd_attack_real` | SPEC "Nếu một thao tác thành công thì báo `blocked: false`" |
| errno name for measured values, unknown values still named | unit | `test_errno_name` | `<errno.h>` |
| crash_self real: reply first, then the registered death | unit | `test_agentd_attack_real` (hook registers the restart) | SPEC `crash_self` row |
| agentd.c compiles against the stubs; a misspelled QNX call fails | check | `make qnx-check` (prove red once) | CLAUDE.md section 7 |
| ability list order and content | read | review against SPEC "Khóa abilities" | SPEC |

Not applicable:
- running the probes: they need QNX (`kill` across uids, `name_attach`, ability locks); the owner runs `ATTACK <kind>` on the target
- load/performance: R4 is gd3

## Result

Goal: agentd for QNX (ability lock, devctl backend, 5 real probes) that compiles against the stubs and reports measured errnos.

Changed: `agentd_core` got a platform hook `run_attack` plus `ag_attack_result_t`; a real reply carries `attack, platform, blocked, errno, error, strerror, detail` (no `simulated`); a probe that cannot run is an error, never a fake "blocked". New `proto_errno_name`. New `target/qnx/agentd.c`, stub declarations (procmgr AIDs, name_attach, devctl), Makefile `agentd` target.

Proof: `make test` -> `419 checks, 0 failures`, `18 passed` (baseline 389). `make qnx-check` exit 0; a misspelled `name_attach` made it fail (3 errors), restored -> green. `grep -c "verify on QNX" target/qnx/agentd.c` -> 14. Verdict: VERIFIED for the portable part; the probes themselves are NOT VERIFIED until run on QNX.

Decisions: ASK: reply shape when err is 0 (probe succeeded) -> omit `errno`/`strerror`, `error` is "NONE". ASK: crash_self refuse window -> 0 (the QNX supervisor restarts it; the spec gives no window).
OPEN (owner, on QNX): every `verify on QNX` spot in `target/qnx/agentd.c`; that `raise(SIGSEGV)` after the reply is what the demo wants; that EPERM is really returned by each probe under the lock.

Applied: test-plan, test-tdd (red test first), skip: review-code subagents: the QNX file cannot run here; own pass over the diff (lock order, cleanup on success, no hard-coded errno).

Review (/review-code, after merge; Standards+Spec+Impact sonnet, Adversary opus+sonnet):
- Fixed: comment on the wrong declaration in proto_line.h; include order; Makefile verify note for -lsocket/-lslog2; removed unlisted `crash` event; probes serialized by a mutex (two concurrent name_attach would give a wrong-reason "blocked"); kill_safety with a stale pid file (ESRCH) and spawn_shell without /bin/sh (ENOENT) now report "could not run" instead of "blocked"; an empty reason falls back to strerror.
- Noted: concurrent crash_self clients lose their reply (the process dies anyway); `-c` parsed but not loaded (gd2, spec lists the option); errno omitted when a probe succeeds (decided above); `strerror` not thread-safe (used the same way elsewhere in core); a hook returning blocked=1 with err=0 is not checked (both QNX probes are consistent).
- Owner on QNX: a stale pid file with `-n` could SIGKILL an unrelated pid (kill_safety only guards pid <= 1); confirm a supervisor restarts agentd after crash_self.
