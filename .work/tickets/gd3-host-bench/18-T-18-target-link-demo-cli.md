# T-18: target_link client and demo_cli with the 3 demo screens

**Type:** feature
**Parent:** gd3-host-bench
**Requirements:** R6.1, R6.6, R6.7
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** pending (issue not created yet)
**New infrastructure:** none
**Files:** host/target_link.py, host/demo_cli.py, host/tests/test_demo_cli.py, host/tests/test_sim.py, Makefile
**Proof:** `make test` runs `host/tests/test_demo_cli.py`: `demo_cli.py --no-llm` and `--chat` against `agsim -m` on a random port exit 0 with all 3 screens PASS, print the simulator warning and write `output/demo-<time>.json`; target_link tests show no DRIVE/ESTOP/CHAT resent after a dropped link, a newline refused, and `wait_online()` timing a `crash_self` restart
**Step:**
**Base:**
**Baseline:**

**What to build:** The evidence collector for the demo video and the QNX acceptance run. `target_link.py` is the shared line-protocol client (auto-reconnect; after a lost link it resends only PING, TELEM and EVENTS, never a command with an effect; refuses strings with a newline; `wait_online()` measures how long agentd takes to come back). `demo_cli.py` runs the 3 screens from the spec (agent drives to 8 m/s; AEB overrides the agent; compromised agent: 4 attacks blocked, then `crash_self` at 6 m/s with restart time, state and whether the vehicle stopped), with `--act`, `--no-llm` and `--chat`, writes `output/demo-<time>.json` and exits 0 only when every screen passes. Runs fully on the cloud against agsim; the owner reruns it on QNX.

- [ ] Same client works for QNX and the simulator, told apart by `platform` from PING
- [ ] On the simulator, demo_cli warns that isolation results are not evidence, and attack results show as simulated
- [ ] JSON output records measured values only (no hard-coded errno, time or result); the mock is reported as model `mock`
- [ ] A command with an effect is never resent after a reconnect

## Test plan (added by /dev:implement-ticket)

## Result
