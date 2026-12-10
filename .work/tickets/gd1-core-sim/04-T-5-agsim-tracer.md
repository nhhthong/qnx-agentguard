# T-5: agsim tracer: PING and TELEM over TCP on Linux

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R2.4, R4.3, R7.1, R8.1, R8.2, R8.3, R8.4, R10.1, R10.2
**Blocked by:** T-2
**Status:** in-progress
**Tracker:** #7
**New infrastructure:** cJSON 1.7.18 in `target/third_party/` (D-4), pytest end-to-end suite (`make test-py`), `host/requirements.txt`
**Files:** target/third_party/cJSON.c, target/third_party/cJSON.h, target/core/proto_line.h, target/core/proto_line.c, target/core/agentd_core.h, target/core/agentd_core.c, target/core/server.h, target/core/server.c, target/sim/agsim.c, host/tests/conftest.py, host/tests/test_sim.py, host/requirements.txt, Makefile, .github/workflows/ci.yml
**Proof:** `make test` (C unit + pytest) passes: agsim on a random port answers PING with `"platform":"sim"`, TELEM with every field and `"obstacle_m":null`, an unknown request with `ok:false`, a 3000-byte line with an error then close
**Step:** build
**Base:** 5ee3534
**Baseline:** green (`make test`: 79 checks, 0 failures)

**What to build:** The first runnable path: `build/host/agsim` runs the controller every 10 ms (`clock_nanosleep` absolute) and serves PING and TELEM on TCP through the shared `agentd_core` request handler, backend function table and server (thread per connection, max 16, 2048-byte lines, SIGPIPE ignored). Later tickets widen this path.

- [ ] cJSON vendored unchanged with its MIT notice
- [ ] `proto_line` parses lines and renders telemetry JSON with the spec field names, `state` as text
- [ ] `agentd_core` dispatches through a backend table; sim backend calls the controller directly
- [ ] server: 16 connections max, overlong line → error then close, `MSG_NOSIGNAL` where available
- [ ] agsim options `-b -p -c -m` accepted, default 127.0.0.1:7777; no config parsing until gd2
- [ ] `make host` builds agsim, `make test-py` runs pytest, `make test` runs both, CI installs requirements; `make test` < 2 min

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
| control loop ticks in agsim | e2e | `test_sim.py::test_ticks_advance` (ticks grow ~100/s) | SPEC agsim "controller chạy … mỗi 10 ms" |

Not applicable:
- performance/load: R4 load is gd3 (`load_gen.py`) on QNX

## Result
