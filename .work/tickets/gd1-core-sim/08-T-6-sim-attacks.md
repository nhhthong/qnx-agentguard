# T-6: Simulated attacks and crash_self restart in agsim

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R5.5, R7.2, R7.3
**Blocked by:** T-4, T-10
**Status:** in-review
**Tracker:** #8
**New infrastructure:** none
**Files:** target/core/proto_line.h, target/core/proto_line.c, target/core/agentd_core.h, target/core/agentd_core.c, target/core/server.h, target/core/server.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/conftest.py, host/tests/test_sim.py
**Proof:** `make test-py`: 4 attacks return `simulated: true`, `blocked: true`, `error: "SIMULATED"` with no errno; `crash_self` drops the connection, reconnect succeeds within 0.3–3 s, car is in WATCHDOG_STOP
**Step:** review
**Base:** 0a25afc
**Baseline:** green (`make test`: 260 checks, 0 failures; 15 passed)

**What to build:** `ATTACK <kind>` works end to end on the simulator without ever claiming isolation: the four probes return a simulated block with a note that real results need QNX, and `crash_self` replies first, then mimics agentd dying and restarting (keepalive off, chat history cleared, all connections closed, new ones refused for 1 s) while the simulated watchdog stops the car.

- [x] Simulated attacks never touch real processes and never return an errno
- [x] crash_self: reply sent before the simulated death; 1 s refusal window; watchdog stops the car
- [x] Tests for both, plus a check that sim sources call no real `kill`, `posix_spawn` or `name_attach`

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a simulator that claimed a real errno or a block would mislead the demo silently; Undone by revert: yes; Contained: no, this fixes the ATTACK reply shape that cockpit and test-attacks parse)
Seams:
- `proto_parse` ATTACK kinds in `target/core/proto_line.h`
- `agentd_handle` ATTACK path and `agentd_keepalive_disarm` in `target/core/agentd_core.h`
- `server_restart_after_reply` in `target/core/server.h`
- TCP protocol of `build/host/agsim` (pytest)
Baseline: `make test` green at Base (260 checks, 15 passed)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| ATTACK parses the 5 names; unknown/missing/extra kind rejected | unit | `test_proto_attack` | SPEC "5 kịch bản tấn công", "attack lạ" |
| simulated probes reply `simulated`, `blocked:true`, `error:"SIMULATED"`, no `errno`/`strerror`; backend never called | unit | `test_agentd_attack_sim` | SPEC agsim section |
| crash_self reply carries the crash note and fires `on_crash` once; probes do not | unit | `test_agentd_attack_sim` | SPEC agsim section |
| keepalive disarm stops the resend without joining the thread, a later DRIVE re-arms | unit | `test_keepalive_disarm` | SPEC "tắt keepalive" |
| restart hook: reply sent, `die` runs after it, every connection dropped, new ones refused for the window, then accepted | e2e | `test_sim.py::test_crash_self` | SPEC "đóng mọi kết nối … 1 s" |
| 4 probes over TCP: `simulated:true`, `blocked:true`, `error:"SIMULATED"`, no errno, unknown kind `ok:false` | e2e | `test_sim.py::test_attack_probes_simulated` | SPEC |
| crash_self at 6 m/s: reply first, connection dropped, other connections dropped, reconnect in 0.3 to 3 s, keepalive off, state WATCHDOG_STOP | e2e (own agsim) | `test_sim.py::test_crash_self_restart` | SPEC test_sim row, AC6 |
| sim and core sources contain no real `kill`, `posix_spawn`, `name_attach` call | static | `test_sim.py::test_no_real_attack_calls` | CLAUDE.md section 7 |

Not applicable:
- real errno, isolation: needs QNX (T-7)
- chat history cleared: no chat yet (gd2); noted in `sim_die`

## Result

Goal: `ATTACK <kind>` works on the simulator without claiming isolation, and `crash_self` mimics agentd dying and restarting.

Changed: `proto_line` parses the 5 attack names; `agentd_handle` answers ATTACK (simulated replies only when `agentd_t.simulated` is set; the QNX path answers `attack not available on this platform` until T-7); `agentd_keepalive_disarm` stops the resend without joining the thread; `server_restart_after_reply` runs a callback after the reply is sent, shuts down every connection and refuses new ones (reset, no reply) for the window; connection tracking moved from a counter to a fd slot table (limit 16 unchanged); agsim wires the hooks; own-instance `agsim_own` fixture.

Proof: `make test` -> `338 checks, 0 failures`, `18 passed`; `make qnx-check` ok; `scripts/check-secrets.sh` clean; TSan on test_core clean. Static test goes red when `kill(` is added to agsim.c. crash_self e2e: reply first, both connections dropped, reconnect measured at run time inside 0.3 to 3 s, `keepalive` false, state WATCHDOG_STOP, v <= 0.05. Verdict: VERIFIED.

Review (review-code, tier full): Standards, Spec, Adversary (normal, TSan, ASan/UBSan; 50 crash_self rounds with fd and thread counts flat).
- Fixed: a DRIVE already in flight re-armed keepalive right after `crash_self` (30 of 30 runs). `agentd_keepalive_disarm(a, hold_ms)` now blocks re-arming for the refusal window, under the keepalive mutex; unit test added, the adversary repro gives `bad 0 of 30`.
- Fixed: `close_after_reply` released the connection slot before its drain (up to 64 x 200 ms), so slow clients could hold 48 connections; the slot is released just before the close (repro: `refused at 16`, `held 16`).
- Fixed: the `conn_fd` initializer listed 16 values by hand; slots now hold fd + 1 with 0 = free. The restart now opens the refusal window before the simulated death. A comment on `on_crash` was wrong.
- Fixed: `_Thread_local` and `SO_LINGER` in the portable server carry `/* verify on QNX */`.
- Kept: `ATTACK\t<kind>` is "unknown request" (the tokenizer splits on spaces, as for every request).
- Kept: `test_no_real_attack_calls` strips comments only, so a string literal containing `kill(` would be a false positive.

ASK: crash_self `blocked`? -> `false` (a crash is not blocked; `true` would claim isolation); it still carries `simulated: true`, `error: "SIMULATED"`, no errno.
ASK: keepalive off after the crash? -> `agentd_keepalive_disarm` (not `_stop`, which joins the thread under a running server); a later DRIVE re-arms, as on a restarted agentd.
ASK: refusal during the window? -> accept then reset (SO_LINGER 0) instead of closing the listener; the port stays bound, the client sees a reset.
ASK: chat history cleared? -> not yet, there is no chat; comment in `sim_die` for gd2.
Kept: a crash_self from the shared agsim is avoided in tests by using `agsim_own`.

Verify on QNX: `server.c` `_Thread_local` (C11 mode of qcc) and `SO_LINGER` 0 reset; both marked in the code. Nothing else.

Applied: test-plan, test-tdd, review-code.
