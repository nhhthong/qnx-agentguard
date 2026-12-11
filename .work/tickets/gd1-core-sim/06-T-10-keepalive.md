# T-10: Keepalive 5 Hz

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R4.4, R2.4, R10.2
**Blocked by:** T-9
**Status:** in-review
**Tracker:** #14
**New infrastructure:** none
**Files:** target/core/agentd_core.h, target/core/agentd_core.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py
**Proof:** `make test` passes: a unit test with an injected period and a counting fake backend shows resends and stop on ESTOP/RESET; test_sim drives 5 m/s once, waits 2 s, TELEM still shows v ≈ 5 and NORMAL, `keepalive` true
**Step:** review
**Base:** ccb5979
**Baseline:** green (`make test`: 13 pytest passed, test_core 0 failures)

**What to build:** After one DRIVE, the car keeps its speed because agentd resends the last applied command every 200 ms; ESTOP and RESET stop the resend, and when agentd dies the watchdog stops the car.

- [x] Last applied DRIVE from any source is stored and resent every 200 ms (period a parameter for tests)
- [x] ESTOP and RESET stop keepalive; TELEM reports `keepalive`
- [x] Tests as in Proof

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a missing resend shows only after the 500 ms watchdog; Undone by revert: yes; Contained: no, the cockpit and demo_cli rely on the car holding its speed)
Seams: `agentd_keepalive_start/stop/active` and `agentd_handle` in `target/core/agentd_core.h`; TCP of `build/host/agsim`
Baseline: `make test` green at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| resends of the applied (clamped) value, new DRIVE replaces it, ESTOP and successful RESET stop it, refused RESET and SCENARIO do not, fresh DRIVE re-arms, TELEM `keepalive` | unit (counting fake backend, 20 ms period) | `test_keepalive` | SPEC "Keepalive 5 Hz" |
| DRIVE 5 once, 2 s later v ~ 5, NORMAL, `keepalive` true; false after ESTOP | e2e | `test_sim.py::test_keepalive_holds_speed` | SPEC "Keepalive 5 Hz", ticket Proof |
| data race in the thread | TSan build of test_core | manual run | n/a |

## Result

Goal: the car keeps its speed after one DRIVE because agentd resends the applied command every 200 ms.

Changed: `agentd_core` gets a keepalive block (`agentd_keepalive_start/stop/active`, state behind `agentd_t.ka`, one mutex that also serializes the backend drive/estop/reset calls so no resend can follow an ESTOP); TELEM reports `keepalive`; agsim starts it with 200 ms; unit test `test_keepalive`; e2e `test_keepalive_holds_speed`; `drive_until` docstring updated.

Proof: `make test` -> `214 checks, 0 failures`, `14 passed`; `make qnx-check` ok; `scripts/check-secrets.sh` clean; TSan build of test_core clean. Verdict: VERIFIED.

Review (review-code, tier full): Standards, Spec, Adversary.
- Fixed: a failed ESTOP left keepalive armed; any ESTOP attempt now disarms it (`test_keepalive` covers it).
- Fixed: the keepalive mutex is held across backend calls, so it now uses `PTHREAD_PRIO_INHERIT` like the controller mutex (`verify on QNX`).
- Not fixed, spec-level (I-2 in notes): the resend replays the applied (clamped) value, so `vehicle_drive` no longer sees a clamped command and LIMITED turns NORMAL within 200 ms. The spec says to store the applied value; resending the raw value would raise `clamp_count` 5 times a second. Owner decides.
- Kept: `agentd_keepalive_stop` frees state and must only run with the server stopped (tests, shutdown).
- Kept: the resend thread is never joined in agsim (runs for the process lifetime); `agentd_keepalive_stop` exists for tests.
- Kept: RESET stops keepalive only when the backend accepts it; a refused RESET and SCENARIO leave it on.

ASK: store the applied (clamped) value or the requested one? -> applied, as the spec says "giá trị đã áp dụng".
ASK: thread start where the agentd (QNX) main lives? -> no QNX agentd exists yet; its ticket must call `agentd_keepalive_start(&a, 200)` after the sandbox step.
Verify on QNX: `PTHREAD_PRIO_INHERIT` on the keepalive mutex; the keepalive thread priority and the lock held across a real devctl call.

Applied: test-plan, test-tdd, review-code.
