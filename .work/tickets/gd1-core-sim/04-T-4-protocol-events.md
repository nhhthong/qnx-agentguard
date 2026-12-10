# T-4: TCP line protocol parser, telemetry JSON and event ring

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R10.1
**Blocked by:** T-1
**Status:** ready
**Tracker:** #6
**New infrastructure:** cJSON 1.7.18 vendored in `target/third_party/`
**Files:** target/core/proto_line.h, target/core/proto_line.c, target/core/events.h, target/core/events.c, target/third_party/cJSON.c, target/third_party/cJSON.h, target/tests/test_core.c, Makefile
**Proof:** `make test-host` prints protocol and event tests passing: every request kind valid and invalid, telemetry JSON with `obstacle_m: null`, ring overflow and newest-n
**Step:**
**Base:**
**Baseline:**

**What to build:** The text protocol on TCP 7777 is parsed and answered in portable C: PING, TELEM, DRIVE, ESTOP, SCENARIO, RESET, EVENTS, ATTACK, CHAT lines up to 2048 bytes become typed requests or a JSON error with `ok:false`, telemetry renders with the spec's JSON names, and a 128-entry event ring returns the newest n oldest-first.

- [ ] Parser rejects missing args, bad numbers, bad ESTOP reason (`^[a-z_]{1,31}$`), out-of-range SCENARIO (0…1000) and EVENTS (1…100), unknown attack, empty CHAT
- [ ] Telemetry JSON field names exactly as R2.4, `state` as text, `obstacle_m` null when < 0
- [ ] Event ring: 128 entries, overflow drops oldest, `EVENTS n` returns newest n oldest-first with `ms`, `kind`, `detail`

## Test plan (added by /dev:implement-ticket)

## Result
