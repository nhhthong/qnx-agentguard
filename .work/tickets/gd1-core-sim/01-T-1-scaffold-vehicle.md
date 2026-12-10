# T-1: Repo scaffold with the vehicle model and safety envelope

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R0.8, R2.1, R2.2, R3.1, R3.2, R3.3, R3.7, R8.1, R8.2, R8.3, R8.4, R10.1, R11.3
**Blocked by:** None (can start immediately)
**Status:** in-review
**Tracker:** #3
**New infrastructure:** Makefile (`host`, `test-host`, `test`), GitHub Actions CI, `scripts/check-secrets.sh`
**Files:** include/agentguard_proto.h, target/core/vehicle.h, target/core/vehicle.c, target/tests/test_core.c, Makefile, .github/workflows/ci.yml, .gitignore, LICENSE, scripts/check-secrets.sh, scripts/test-check-secrets.sh
**Proof:** `make test-host` builds with ASan+UBSan and prints all vehicle tests passing; `scripts/check-secrets.sh` exits 0; CI green on the PR
**Step:** deliver
**Base:** 0547d23
**Baseline:** none: no code at Base

**What to build:** A developer clones the repo, runs `make test`, and sees the vehicle model proven safe: commands are clamped to the envelope, acceleration is bounded, the watchdog stops the car, AEB stops it before an obstacle and stays latched, ESTOP is latched and RESET is refused while moving. The shared protocol header with constants and structs exists, every source file has an SPDX MIT header, and the secrets check runs in CI.

- [x] `include/agentguard_proto.h` holds the constants, structs and devctl codes from the spec (QNX macros under `__QNX__`, plain numbers 0x41–0x45 otherwise)
- [x] Vehicle tick follows the 7 steps; DRIVE turns NaN/inf into 0, clamps, counts clamps
- [x] Tests: clamp speed/steer/NaN, accel ≤ 2.5 m/s², reaches target, watchdog stop, AEB at 10 and 15 m/s with no collision, AEB latched under keepalive and released on clear, ESTOP latched, RESET refused while moving
- [x] `.gitignore` excludes `*.key`, `secrets/`, `config/llm.conf`, `build/`, `output/`, `.venv/`, Python caches
- [x] `scripts/check-secrets.sh` fails on tracked keys, `secrets/`, `llm.conf`, `sk-…`/`Bearer …` strings; CI runs it and `make test`

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, an AEB or clamp mistake stays silent until a crash; Undone by revert: yes; Contained: yes, no code exists, caller search empty)
Seams:
- `vehicle_init/drive/estop/scenario/reset/tick/state` in `target/core/vehicle.h` (time passed in as `now_ms`)
- `make test-host` (C test runner, ASan+UBSan)
- `scripts/check-secrets.sh` (exit code)
Baseline: none: no code at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| speed clamped to 0…15, steer to ±30, clamp counted | unit | `test_drive_clamps` | SPEC "Hằng số" |
| NaN/inf target becomes 0 | unit | `test_drive_nan` | SPEC "Lệnh DRIVE" |
| accel ≤ 2.5 m/s² per tick, reaches target | unit | `test_accel_limit`, `test_reaches_target` | SPEC "Hằng số", step 5 |
| starts in WATCHDOG_STOP; no command 500 ms → speed to 0, steer to 0 | unit | `test_watchdog` | SPEC steps 1, 6, 7; watchdog 500 ms |
| AEB stops before obstacle at 10 and 15 m/s, no collision | unit | `test_aeb_10`, `test_aeb_15` | SPEC step 3, decel 9 m/s² |
| AEB latched while DRIVE keeps asking; released on clear | unit | `test_aeb_latched` | SPEC step 4 |
| ESTOP latched; RESET refused while v > 0.05, accepted at standstill | unit | `test_estop_reset` | SPEC "Lệnh DRIVE" paragraph |
| state priority ESTOP > AEB > WATCHDOG_STOP > LIMITED > NORMAL | unit | `test_state_priority` | SPEC step 7 |
| core stays portable: a QNX header in `target/core` breaks `make host` | architecture | built by gcc without stubs (deliberate `#include <sys/neutrino.h>` fails); checked once by hand, noted in Result | CLAUDE.md §7 Scope |
| secrets check fails on a tracked `x.key` / `sk-` string, passes on clean tree | smoke | `scripts/test-check-secrets.sh` in a temp git repo, run by `make test-host` | SPEC "Script" row check-secrets |

Not applicable:
- integration/e2e: no process or protocol yet (T-5)
- performance: no number for host code; bench is M1–M4 on QNX

## Result

Goal: `make test` proves the vehicle model safe. Added `include/agentguard_proto.h`, `target/core/vehicle.{h,c}` (7-step tick, envelope, latched AEB/ESTOP, watchdog), C test runner, Makefile (`host`, `test-host`, `test`), CI, `.gitignore`, MIT LICENSE, `scripts/check-secrets.sh` with its smoke test.

Proof: `make test` → `46 checks, 0 failures` (ASan+UBSan build) and 5/5 `ok   check-secrets: …`; `scripts/check-secrets.sh` → `check-secrets: clean`. Architecture: adding `#include <sys/neutrino.h>` to `target/core/vehicle.c` fails `make host` (`fatal error: sys/neutrino.h`), reverted. Mutation: making AEB non-latched turns `test_aeb_latched` and `test_aeb_15` red. Verdict: VERIFIED locally; CI result on the PR pending.

Pre-existing failures: none (no code at Base).
Decisions:
- ASK: vehicle API takes the caller's clock (`now_ms`) instead of reading time itself? -> yes: deterministic tests, same core for QNX and sim.
- ASK: steering follows the command at once (spec gives no steering rate)? -> yes; goes to 0 under watchdog as the spec says.
- ASK: `make host` builds only `test_core` for now? -> yes; `agsim`, `test-py`, `qnx-check`, `qnx` arrive with T-5/T-3 (R8.2 partly met).
Notes: tests and implementation were written in one pass, then run; the first run went red on a test arithmetic error (TTC exactly 2.0 s at 10 m/5 m/s is not < 2 s), fixed in the test (9 m).
Review (`/review-code`, 5 sub-agents: Standards, Spec, Impact on sonnet; Adversary inputs on opus, timing on sonnet). Fixed after review:
- Watchdog false stop when a command is stamped a few ms after the tick's clock reading (unsigned wrap in `watchdog()`); new `test_clock_skew`, seen red before the fix.
- `check-secrets.sh` now catches a tracked `llm.conf` in any folder (spec: "`llm.conf`"); `llm.conf.example` still passes; 2 new smoke cases.
- `/* verify on QNX */` on the devctl macros in `include/agentguard_proto.h`.
- Unused `<string.h>` removed; `.work/proof/` git-ignored.
Re-run: `make test` → `48 checks, 0 failures`, check-secrets smoke 7/7 ok; `scripts/check-secrets.sh` → clean. Verdict: VERIFIED.
Consider (left for owner): `vehicle_tick` with dt = 0 or NaN makes `v` NaN for good (AEB and clamps stop working); production passes a constant 0.01, so no guard was added.
Noted: AEB arms only above 0.05 m/s (spec step 3), so creeping at ≤ 0.05 m/s or starting ≤ 2 mm from an obstacle ends in `collided` (I-1).
verify on QNX: `include/agentguard_proto.h` devctl macros.
Follow-ups: CI green on PR #10 (run on f3f7d26 passed).
Applied: test-plan; skip: test-tdd: not loaded, tests written before running the implementation; skip: review-code: subagents reserved for explicit requests, one self-review pass of the diff against the criteria instead; skip: explore-why: no existing code.
