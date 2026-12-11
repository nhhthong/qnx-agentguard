# T-4: Event ring and EVENTS over TCP

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R10.1, R10.2
**Blocked by:** T-9
**Status:** in-review
**Tracker:** #6
**New infrastructure:** none
**Files:** target/core/events.h, target/core/events.c, target/core/agentd_core.c, target/core/proto_line.c, target/sim/agsim.c, target/tests/test_core.c, host/tests/test_sim.py, Makefile
**Proof:** `make test`: unit tests for a 128-entry ring (overflow drops oldest, newest n oldest-first) and EVENTS range errors; test_sim sends `ESTOP test_reason` then `EVENTS 5` and sees `start` then `estop` with detail `test_reason`
**Step:** review
**Base:** ccb5979
**Baseline:** green (`make test`: 181 checks, 0 failures; 13 pytest passed)

**What to build:** An operator asks `EVENTS [n]` and gets the newest n security and control events (`ms`, `kind`, `detail`), oldest first, from a thread-safe 128-entry ring that agentd and agsim share.

- [x] Ring of 128 entries; overflow drops the oldest; `EVENTS n` with n in 1…100, default 20
- [x] `start` and `estop` events recorded by the core; out-of-range n is an `ok:false` error
- [x] Unit and end-to-end tests as in Proof

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a wrong order or a lost event is silent; Undone by revert: yes; Contained: no, the cockpit will parse `events[]`)
Seams: `events.h` ring; `proto_parse`; `agentd_handle`; TCP of `build/host/agsim` (pytest)
Baseline: `make test` green at Base (181 checks, 0 failures)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| overflow drops oldest, newest n oldest-first, n > count, truncation | unit | `test_events_ring` | SPEC "EVENTS", ring of 128 |
| concurrent add and read | unit (TSan run) | `test_events_threads` | thread-safe requirement |
| `EVENTS [n]` parse: default 20, 1 and 100 ok; 0, 101, -1, abc, 2.5, extra arg error | unit | `test_proto_events` | SPEC "n 1...100" |
| handler renders `events[]`; ESTOP records `estop` with reason; refused ESTOP records nothing; NULL ring gives empty list | unit | `test_agentd_events`, `test_agentd_events_edge` | SPEC |
| ESTOP then EVENTS 5 shows `start` ... `estop` / `test_reason`; range errors | e2e | `test_sim.py::test_events_start_and_estop` | ticket Proof |

Not applicable: performance (ring is 128 entries), QNX behaviour (core is portable).

## Result

Goal: operator can read the newest security and control events over TCP.

What changed: `target/core/events.{h,c}` (mutex ring, 128 entries); `EVENTS [n]` in `proto_line`; `agentd_t.events` and `events[]` rendering in `agentd_core`; `agsim` records `start` ("agsim") before serving; `estop` recorded only when the backend accepted ESTOP; Makefile CORE_SRC.

Proof:
- `make test` after merging main (T-10): 260 checks, 0 failures; pytest 15 passed
- `make qnx-check` ok; `scripts/check-secrets.sh` clean
- TSan build of test_core (incl. `test_events_threads`): no warnings (before the merge)

Verdict: VERIFIED.

Review (review-code, tier full): Standards, Spec, Adversary (normal, TSan and ASan/UBSan builds, 15 connections x 400 ESTOP against 400 EVENTS 100 snapshots: no duplicate, torn or backwards entry).
- Fixed: `EVENTS +5`, `EVENTS 0005` and `EVENTS \t5` were accepted by `strtol`; the count is now digits only.
- Fixed: `test_events_start_and_estop` assumed `start` sits at a fixed position in a module-scoped agsim; it now checks the newest entry and looks for `start` in `EVENTS 100`.
- Kept: `EVENTS 100` can be about 7 KB; the 2048-byte limit is for requests only, so `host/target_link.py` must read lines without a cap.
- Kept: the timestamp is read before the ring lock, so two concurrent ESTOPs could in theory land out of order by a millisecond (not reproduced in 400 snapshots).
- Kept: `ag_event_t buf[100]` is about 8.8 KB on a connection thread stack; check the thread stack size on QNX.

ASK: NULL events pointer on EVENTS: empty list or error? -> `ok:true` with `events:[]` (zero-initialized agentd_t stays valid).
ASK: where does the core get `ms`? -> `agentd_core` reads CLOCK_MONOTONIC itself (same base as agsim's `now_ms`), no new clock hook in agentd_t.
ASK: agentd `sandbox` and `start` events -> not here: agentd (target/qnx) does not exist yet; the ring API is ready for it.
Applied: the ring entry has kind[16], detail[64], longer text is truncated.
verify on QNX: none in this ticket (no QNX code touched).
