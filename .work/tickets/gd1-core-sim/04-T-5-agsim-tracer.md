# T-5: agsim tracer: PING and TELEM over TCP on Linux

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R4.3, R7.1, R8.1, R8.2, R8.3, R8.4, R10.1, R10.2
**Blocked by:** T-2
**Status:** in-review
**Tracker:** #7
**New infrastructure:** cJSON 1.7.18 in `target/third_party/` (D-4), pytest end-to-end suite (`make test-py`), `host/requirements.txt`
**Files:** target/third_party/cJSON.c, target/third_party/cJSON.h, target/core/proto_line.h, target/core/proto_line.c, target/core/agentd_core.h, target/core/agentd_core.c, target/core/server.h, target/core/server.c, target/sim/agsim.c, host/tests/conftest.py, host/tests/test_sim.py, host/requirements.txt, Makefile, .github/workflows/ci.yml
**Proof:** `make test` (C unit + pytest) passes: agsim on a random port answers PING with `"platform":"sim"`, TELEM with every field and `"obstacle_m":null`, an unknown request with `ok:false`, a 3000-byte line with an error then close
**Step:** deliver
**Base:** 5ee3534
**Baseline:** green (`make test`: 79 checks, 0 failures)

**What to build:** The first runnable path: `build/host/agsim` runs the controller every 10 ms (`clock_nanosleep` absolute) and serves PING and TELEM on TCP through the shared `agentd_core` request handler, backend function table and server (thread per connection, max 16, 2048-byte lines, SIGPIPE ignored). Later tickets widen this path.

- [x] cJSON vendored unchanged with its MIT notice
- [x] `proto_line` parses lines and renders telemetry JSON with the spec field names, `state` as text
- [x] `agentd_core` dispatches through a backend table; sim backend calls the controller directly
- [x] server: 16 connections max, overlong line → error then close, `MSG_NOSIGNAL` where available
- [x] agsim options `-b -p -c -m` accepted, default 127.0.0.1:7777; no config parsing until gd2
- [x] `make host` builds agsim, `make test-py` runs pytest, `make test` runs both, CI installs requirements; `make test` < 2 min

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a wrong field name or a server that hangs on a long line is silent until the host tools read it; Undone by revert: yes; Contained: no, this fixes the wire format that cockpit, demo_cli and target_link (gd3) parse)
Seams:
- `proto_parse` and `proto_telem_json` in `target/core/proto_line.h`
- `agentd_handle` with a backend table in `target/core/agentd_core.h`
- TCP line protocol of `build/host/agsim` (pytest)
Baseline: `make test` green at Base (79 checks, 0 failures)

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| PING, TELEM parse; unknown, empty, lowercase rejected | unit | `test_proto_parse` | SPEC "Giao thức TCP 7777" |
| telemetry JSON names, `state` as text, `obstacle_m` null, `keepalive` | unit | `test_proto_telem_json` | SPEC TELEM row |
| handler replies via a fake backend: PING `platform`/`agent_ready`/`model`, unknown `ok:false` with `error` | unit | `test_agentd_handle` | SPEC PING row, "mỗi phản hồi là một dòng JSON có trường `ok`; khi lỗi có thêm `error`" |
| agsim answers PING `platform: "sim"` and TELEM with every field over TCP | e2e | `test_sim.py::test_ping`, `::test_telem_fields` | SPEC PING/TELEM rows, agsim section |
| unknown request → `ok:false` | e2e | `test_sim.py::test_unknown` | SPEC |
| 3000-byte line → error then close | e2e | `test_sim.py::test_long_line` | SPEC "dòng quá 2048 byte thì trả lỗi rồi đóng" |
| 17th connection refused, first 16 served | e2e | `test_sim.py::test_connection_limit` | SPEC "tối đa 16" |
| a NUL byte inside a line → `ok:false`, connection stays usable (review fix) | e2e | `test_sim.py::test_nul_byte` | SPEC "mỗi yêu cầu là một dòng" |
| control loop ticks in agsim | e2e | `test_sim.py::test_ticks_advance` (ticks grow ~100/s) | SPEC agsim "controller chạy … mỗi 10 ms" |

Not applicable:
- performance/load: R4 load is gd3 (`load_gen.py`) on QNX

## Result

Goal: first runnable path: agsim on Linux serves PING and TELEM over TCP 7777 from a 10 ms controller loop.

Changed: vendored cJSON 1.7.18 (unchanged, MIT notice kept); `proto_line` (parse, telemetry JSON); `agentd_core` (handler over a backend table); `server` (thread per connection, max 16, 2048-byte lines, SIGPIPE ignored, `MSG_NOSIGNAL`, drain before close so the client reads the error instead of a reset); `agsim`; pytest suite; CI installs Python requirements.

Proof: `make test` -> `118 checks, 0 failures`, `7 passed in 0.81s`; `make qnx-check` ok; TSan on test_core clean. Verdict: VERIFIED.

Review (review-code, tier full): Standards, Spec, Adversary inputs, Adversary timing.
- Fixed: a NUL byte inside a line truncated the request (`PING\0garbage` answered as PING). The server now replies `NUL byte in request`; `test_nul_byte` was red on the old code, green now.
- Fixed: unused `SIM_SERVED_PRIO` removed; T-9 passes the served priority when it adds DRIVE.
- Kept: `-c` accepted but ignored until gd2 (spec lists the option); `host/requirements.txt` holds the spec's full list (spec names its content).
- Kept: 2048 bytes + `\r\n` is "line too long"; the limit counts the CR. Owner may decide otherwise.
- Not a defect: rapid connect-then-close (client closes first) stalls ~1 s on some connects. A 10-line Python thread-per-connection server that also waits for EOF stalls the same way (300 connects: 16.4 s, worst 1.03 s), so it is kernel TCP behaviour in this container, not agsim. Larger listen backlog tried, no fix, reverted.
- Kept: no idle timeout; a client that never finishes a line holds its slot until it closes (spec sets none).
- Kept: test timing waits (`sleep(0.2)`, 30-70 ticks in 0.5 s) are loose bounds, commented.

ASK: `last_cmd_age_ms` when never commanded? -> `null`.
ASK: `model` without `-m`? -> `null`.
ASK: 17th connection? -> reply `too many connections`, then close.
ASK: SPDX line in vendored cJSON? -> no, third-party file kept byte-identical.

Verify on QNX: none in this ticket's code (server.c uses POSIX sockets; check `SO_RCVTIMEO` and shutdown-drain behaviour when agentd runs on QNX in T-7).

Applied: test-plan, test-tdd, review-code.

