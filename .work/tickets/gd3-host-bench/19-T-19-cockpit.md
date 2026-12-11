# T-19: Browser cockpit with live telemetry, chat and attack cards

**Type:** feature
**Parent:** gd3-host-bench
**Requirements:** R6.2, R6.3, R6.4, R6.5
**Blocked by:** T-18
**Status:** ready
**Tracker:** pending (issue not created yet)
**New infrastructure:** Starlette + sse-starlette + uvicorn web server on 127.0.0.1:8080 (already in host/requirements.txt)
**Files:** host/cockpit.py, host/static/cockpit.html, host/tests/test_cockpit.py
**Proof:** `make test` runs `host/tests/test_cockpit.py` against `agsim -m`: `GET /` serves the page with no external URL, `/api/stream` sends `telem` at about 10 Hz plus `event`/`info`/`offline`, `/api/chat` drives the car, `/api/cmd` accepts the whitelist and returns 400 for anything else (CHAT included), events are deduplicated and a `link` event with the gap in ms follows a `crash_self`
**Step:**
**Base:**
**Baseline:**

**What to build:** The screen shown in the demo video. `cockpit.py` binds 127.0.0.1:8080 with 3 separate target connections (telemetry, commands, chat), streams telemetry by SSE, polls `EVENTS 50` every 0.5 s with dedupe on (ms, kind, detail) and adds `link` events when agentd drops and returns. `cockpit.html` is the 3-column dark layout from the spec (vehicle and control-loop figures with buttons; chat with one coloured line per tool decision; 5 attack buttons, result cards and security events), works offline with no CDN, and its header shows `QNX 8.0 target` or `SIMULATOR (not QNX)`, the model and the link state. Runs fully on the cloud against agsim.

- [ ] `/api/cmd` regex whitelist: DRIVE, ESTOP, SCENARIO, RESET and the 5 ATTACK kinds; everything else is 400
- [ ] `/api/chat` takes 1 to 1000 characters
- [ ] No third-party logo, brand name, font or script from a CDN
- [ ] On the simulator, attack cards read "simulated block (no kernel involved)"; on QNX they show the errno from the reply
- [ ] Control-loop figures are labelled as safety_ctrl's own measurements

## Test plan (added by /dev:implement-ticket)

## Result
