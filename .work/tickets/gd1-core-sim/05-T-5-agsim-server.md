# T-5: agentd core, TCP server, keepalive and the agsim simulator

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R4.3, R4.4, R7.1, R10.2
**Blocked by:** T-2, T-4
**Status:** ready
**Tracker:** #7
**New infrastructure:** pytest end-to-end suite (`make test-py`), `host/requirements.txt`
**Files:** target/core/agentd_core.h, target/core/agentd_core.c, target/core/server.h, target/core/server.c, target/sim/agsim.c, config/sim.conf, host/tests/test_sim.py, host/tests/conftest.py, host/requirements.txt, Makefile, .github/workflows/ci.yml
**Proof:** `make test` runs agsim on a random port and pytest passes: PING `platform: "sim"`, bad requests, DRIVE clamped, keepalive holds speed > 1.5 s, AEB stop, ESTOP/RESET; CHAT answers "agent unavailable" until gd2
**Step:**
**Base:**
**Baseline:**

**What to build:** On Linux, `build/host/agsim` runs the controller every 10 ms and serves the same request handling as agentd over TCP: a thread per connection (max 16), 2048-byte lines, CHAT serialized, SIGPIPE ignored. A keepalive thread resends the last applied DRIVE every 200 ms until ESTOP or RESET. The backend is a function table so QNX agentd later plugs in devctl.

- [ ] `agentd_core` handles every request through a backend table; simulator backend calls the controller directly with `served_prio` 10
- [ ] Server: 16 connections max, overlong line → error then close, `MSG_NOSIGNAL` where available
- [ ] Keepalive 5 Hz; ESTOP and RESET stop it
- [ ] agsim options `-b -p -c -m`, default 127.0.0.1:7777, reads `config/sim.conf`
- [ ] `test_sim.py` covers the Proof cases; `make test` stays under 2 minutes

## Test plan (added by /dev:implement-ticket)

## Result
