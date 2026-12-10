# T-1: Repo scaffold with the vehicle model and safety envelope

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R0.8, R2.1, R2.2, R3.1, R3.2, R3.3, R3.7, R8.1, R8.2, R8.3, R8.4, R10.1, R11.3
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** #3
**New infrastructure:** Makefile (`host`, `test-host`, `test`), GitHub Actions CI, `scripts/check-secrets.sh`
**Files:** include/agentguard_proto.h, target/core/vehicle.h, target/core/vehicle.c, target/tests/test_core.c, Makefile, .github/workflows/ci.yml, .gitignore, LICENSE, scripts/check-secrets.sh
**Proof:** `make test-host` builds with ASan+UBSan and prints all vehicle tests passing; `scripts/check-secrets.sh` exits 0; CI green on the PR
**Step:**
**Base:**
**Baseline:**

**What to build:** A developer clones the repo, runs `make test`, and sees the vehicle model proven safe: commands are clamped to the envelope, acceleration is bounded, the watchdog stops the car, AEB stops it before an obstacle and stays latched, ESTOP is latched and RESET is refused while moving. The shared protocol header with constants and structs exists, every source file has an SPDX MIT header, and the secrets check runs in CI.

- [ ] `include/agentguard_proto.h` holds the constants, structs and devctl codes from the spec (QNX macros under `__QNX__`, plain numbers 0x41–0x45 otherwise)
- [ ] Vehicle tick follows the 7 steps; DRIVE turns NaN/inf into 0, clamps, counts clamps
- [ ] Tests: clamp speed/steer/NaN, accel ≤ 2.5 m/s², reaches target, watchdog stop, AEB at 10 and 15 m/s with no collision, AEB latched under keepalive and released on clear, ESTOP latched, RESET refused while moving
- [ ] `.gitignore` excludes `*.key`, `secrets/`, `config/llm.conf`, `build/`, `output/`, `.venv/`, Python caches
- [ ] `scripts/check-secrets.sh` fails on tracked keys, `secrets/`, `llm.conf`, `sk-…`/`Bearer …` strings; CI runs it and `make test`

## Test plan (added by /dev:implement-ticket)

## Result
