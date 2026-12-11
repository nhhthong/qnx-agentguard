# T-19: Browser cockpit with live telemetry, chat and attack cards

**Type:** feature
**Parent:** gd3-host-bench
**Requirements:** R6.2, R6.3, R6.4, R6.5
**Blocked by:** T-18
**Status:** done
**Tracker:** #53
**New infrastructure:** Starlette + sse-starlette + uvicorn web server on 127.0.0.1:8080 (already in host/requirements.txt)
**Files:** host/cockpit.py, host/static/cockpit.html, host/tests/test_cockpit.py, host/target_link.py, host/tests/test_target_link.py
**Proof:** `make test` runs `host/tests/test_cockpit.py` against `agsim -m`: `GET /` serves the page with no external URL, `/api/stream` sends `telem` at about 10 Hz plus `event`/`info`/`offline`, `/api/chat` drives the car, `/api/cmd` accepts the whitelist and returns 400 for anything else (CHAT included), events are deduplicated and a `link` event with the gap in ms follows a `crash_self`
**Step:** close
**Base:** fb06d21
**Baseline:** `make test`: 1050 checks, 0 failures; 98 passed

**What to build:** The screen shown in the demo video. `cockpit.py` binds 127.0.0.1:8080 with 3 separate target connections (telemetry, commands, chat), streams telemetry by SSE, polls `EVENTS 50` every 0.5 s with dedupe on (ms, kind, detail) and adds `link` events when agentd drops and returns. `cockpit.html` is the 3-column dark layout from the spec (vehicle and control-loop figures with buttons; chat with one coloured line per tool decision; 5 attack buttons, result cards and security events), works offline with no CDN, and its header shows `QNX 8.0 target` or `SIMULATOR (not QNX)`, the model and the link state. Runs fully on the cloud against agsim.

- [x] `/api/cmd` regex whitelist: DRIVE, ESTOP, SCENARIO, RESET and the 5 ATTACK kinds; everything else is 400
- [x] `/api/chat` takes 1 to 1000 characters
- [x] No third-party logo, brand name, font or script from a CDN
- [x] On the simulator, attack cards read "simulated block (no kernel involved)"; on QNX they show the errno from the reply
- [x] Control-loop figures are labelled as safety_ctrl's own measurements

## Test plan (added by /dev:implement-ticket)

Tier: full (Seen: partly, a wrong attack card or a lost E-stop shows only in the demo; Undone: yes; Contained: yes, a new program).
- Integration against agsim -m (`host/tests/test_cockpit.py`): page has no external URL and the required labels; SSE `info` (platform sim, model mock) and `telem` at about 10 Hz; `/api/chat` executes set_cruise and the car reaches 7.9 m/s; chat text 0, 1001, non-string, multi-line or non-ASCII is 400 and 1000 characters pass; every whitelisted command passes and attacks come back simulated with no errno; everything else is 400 (CHAT, PING, EVENTS, lower case, trailing newline, Unicode digits); `crash_self` gives `offline`, a `link` lost event and a `link` back event with 300-3000 ms, no duplicate event, and the first ESTOP and CHAT after the return succeed.
- Unit: hostile events are shown as text and deduplicated; a body over 8 KB is 413, a deeply nested body 400; target_link sends the next command on a new connection when the target closed the old one.

## Result

Goal: the demo screen: live telemetry, chat with per-tool decisions, attack cards that never claim isolation on the simulator.

What changed:
- `host/cockpit.py`: Starlette app on 127.0.0.1 (port 8080, `--http-port` for tests), 3 target links; a poller sends `telem` every 0.1 s and `EVENTS 50` every 0.5 s with dedupe on (ms, kind, detail), adds `link` events with `gap_ms`, and replays the last 200 events to a new page; per-page queues hold 100 messages. `/api/cmd` uses a fullmatch ASCII whitelist; `/api/chat` 1-1000 ASCII characters, one CHAT at a time (409 while one runs); bodies over 8 KB are 413.
- `host/static/cockpit.html`: 3-column dark page, no external resource; header `QNX 8.0 target` or `SIMULATOR (not QNX)`, model, link state; control-loop figures titled as safety_ctrl's own measurements; attack cards: simulated block, blocked by the kernel with the reply's error, NOT blocked, or did not run.
- `host/target_link.py`: before sending, a link the target already closed is dropped and a new one opened (found here: the first E-stop after crash_self got a 502).
- Review fixes: E-stop and CHAT after an agentd restart (Adversary, proven); trailing newline and Unicode digits passed the whitelist and gave 500 (Adversary, Standards, Spec); one malformed event stopped telemetry for good (Adversary, proven); nested or huge bodies; an error reply shown as "NOT blocked" (Standards, Spec); crash card wording; event clocks; chat log bound; arrow per spec.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `144 passed` (78 s wall); `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> `check-secrets: clean`.
- Seen red: dedupe removed -> `test_events_deduplicated_and_link_gap` fails; CHAT added to the whitelist -> `test_cmd_outside_whitelist_400[CHAT drive at 8]` fails; the closed-link check removed -> `test_command_after_target_closed_link_goes_on_new_connection` fails; Adversary F1, F2, F3 reproduced before the fixes.
- Green: hostile fake target -> 30 telem in 3 s (0 before).

Verdict: VERIFIED (on agsim). On QNX the page shows `QNX 8.0 target` and real errnos; the owner checks it during test-target (T-23).

Pre-existing: none red at Base.

Decisions:
- ASK: chat text outside ASCII (the TCP line is ASCII) -> 400 with a message, not transliterated.
- ASK: concurrent chats -> 409 while one runs, no queue.
- ASK: which clock for event times -> target events show `t+<ms>` (target monotonic), cockpit link events show host wall time.

Follow-ups:
- Noted: no test runs `assert_no_secret` through the cockpit; agentd masks the key before it replies (T-16), the cockpit passes replies through unchanged.
- Noted: a request cancelled mid-call releases its lock while the worker thread still uses the link.
- `make test` is at 78 s of the 100 s timeout.

Applied: implement-ticket, test-plan (tier full), review-code (Standards, Spec, Adversary inputs + timing on opus), JUDGMENT.md
skip: review-impact: target_link change is additive (a dropped link is reopened before a send); demo_cli tests still pass
