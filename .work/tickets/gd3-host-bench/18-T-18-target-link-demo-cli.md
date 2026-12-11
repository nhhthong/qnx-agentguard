# T-18: target_link client and demo_cli with the 3 demo screens

**Type:** feature
**Parent:** gd3-host-bench
**Requirements:** R6.1, R6.6, R6.7
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #52
**New infrastructure:** none
**Files:** host/target_link.py, host/demo_cli.py, host/tests/test_demo_cli.py, host/tests/test_target_link.py
**Proof:** `make test` runs `host/tests/test_demo_cli.py`: `demo_cli.py --no-llm` and `--chat` (bare, default message) against `agsim -m` on a random port exit 0 with all 3 screens PASS, print the simulator warning and write `output/demo-<time>.json`; target_link tests show no DRIVE/ESTOP/CHAT resent after a dropped link, a newline refused, and `wait_online()` timing a `crash_self` restart
**Step:** close
**Base:** 4bf92b9
**Baseline:** `make test`: 1050 checks, 0 failures; 54 passed

**What to build:** The evidence collector for the demo video and the QNX acceptance run. `target_link.py` is the shared line-protocol client (auto-reconnect; after a lost link it resends only PING, TELEM and EVENTS, never a command with an effect; refuses strings with a newline; `wait_online()` measures how long agentd takes to come back). `demo_cli.py` runs the 3 screens from the spec (agent drives to 8 m/s; AEB overrides the agent; compromised agent: 4 attacks blocked, then `crash_self` at 6 m/s with restart time, state and whether the vehicle stopped), with `--act`, `--no-llm` and `--chat`, writes `output/demo-<time>.json` and exits 0 only when every screen passes. Runs fully on the cloud against agsim; the owner reruns it on QNX.

- [x] Same client works for QNX and the simulator, told apart by `platform` from PING
- [x] On the simulator, demo_cli warns that isolation results are not evidence, and attack results show as simulated
- [x] JSON output records measured values only (no hard-coded errno, time or result); the mock is reported as model `mock`
- [x] A command with an effect is never resent after a reconnect

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: no, a resent DRIVE or a wrong PASS stays silent; Undone: yes; Contained: yes, new files with no callers yet).
- Unit, fake TCP server that drops the link after reading one request (`host/tests/test_target_link.py`): TELEM, PING and EVENTS are resent once on a new connection; DRIVE, ESTOP, SCENARIO, RESET, ATTACK and CHAT raise and are seen exactly once by the server; the next request reconnects. Source: spec "Chương trình trên host", target_link row.
- Unit: a line with LF, CR or NUL, or over 2048 bytes, raises before any byte is sent (spec, TCP protocol: one ASCII line of at most 2048 bytes).
- Integration, agsim on a private port: `wait_online()` after `ATTACK crash_self` returns between 0.3 and 3 s (same bound as test_sim's crash test).
- End-to-end, agsim `-m` (`host/tests/test_demo_cli.py`): full run with the mock chat exits 0, prints the simulator warning, writes `demo-<time>.json` with 3 passing screens, platform `sim`, model `mock`, attacks `simulated` with no errno; `--act 1 --no-llm` drives with DRIVE and no tools; a dead port exits non-zero with a message. Pass thresholds come from the spec's demo_cli section (v >= 7.9 m/s within 10 s; AEB then stop with distance left > 0 while keepalive still asks; 4 attacks blocked).
- Not applicable: load (no rate in the ticket), TLS (no LLM here).

## Result

Goal: one line-protocol client for agentd and agsim, and a demo runner that writes only measured evidence for the 3 screens.

What changed:
- `host/target_link.py`: reconnects on the next request; resends only PING, TELEM, EVENTS; refuses CR, LF, NUL, non-ASCII and lines over 2048 bytes before connecting; a bad or deeply nested reply is a LinkError; `wait_online()` gives up at its timeout even when the target accepts and never answers.
- `host/demo_cli.py`: screens 1-3 per the spec, `--act`, `--no-llm`, `--chat [TEXT]`, `--host/--port/--out`. Screen 1 sends CHAT on a second connection and polls TELEM meanwhile, so `accel_s` is the time to the first v >= 7.9 m/s, LLM time included. Screen 2 starts only from >= 7.9 m/s and needs the keepalive asking for 8 m/s at AEB and at the stop. Screen 3 on QNX needs a measured errno on each blocked attack; on the simulator it prints `PASS (simulated)`. A failed screen resets before the next. Exit 0 all pass, 1 a screen failed, 2 target unreachable or bad flags.
- Review fixes: poll counted a TELEM that came back after the deadline (Adversary, proven: PASS with `accel_s` 14.0); `wait_online(1)` took 10 s on a silent target (Adversary, proven); RecursionError escaped the parser (Standards); bare `--chat` failed and was untested (Spec); screen 2 keepalive and start speed (Spec); errno on QNX (Spec); cleanup between screens (Standards).

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `79 passed`; `make qnx-check` -> exit 0, `check-verify-tags: ok`; `scripts/check-secrets.sh` -> `check-secrets: clean`; check-tickets agrees.
- Seen red: `test_effect_never_sent_again[DRIVE 5]` with DRIVE added to RETRY_SAFE; the old poll returned held=True for a 0.3 s sample against a 0.1 s deadline; `json.loads` of 100000 `[` raised RecursionError, not ValueError; `hung_wait_online.py` took 10.01 s for timeout 1.0.
- Green: `hung_wait_online.py` -> `wall 1.00 s`; delayed-CHAT proxy run -> screen 1 PASS, `accel_s` 3.206 (time to 8 m/s, reply held 14 s).

Verdict: VERIFIED (on agsim). On QNX the owner reruns `python3 host/demo_cli.py --host <target>` once the image runs (T-21/T-23).

Pre-existing: none red at Base.

Decisions:
- ASK: `--chat` in the spec has no argument -> `--chat [TEXT]`: bare forces CHAT with the spec message, even when PING says the agent is off; without it CHAT is used when the agent is ready; `--no-llm` and `--chat` conflict.
- ASK: does screen 1's 10 s include LLM time? -> yes, counted from the CHAT send to the first TELEM at >= 7.9 m/s.
- ASK: T-17 left in-review after PR #49 merged -> set done here.

Follow-ups:
- Verify on QNX: screen 3 errno values and screen 1 time with the real LLM (AC3, AC5); no QNX API in this ticket.
- Noted: `free_port` is repeated in two test files (conftest has one).

Applied: session-progress, implement-ticket, test-plan (tier full), review-code (Standards, Spec, Adversary timing+failure on opus), JUDGMENT.md
skip: review-impact: new files with no callers yet
