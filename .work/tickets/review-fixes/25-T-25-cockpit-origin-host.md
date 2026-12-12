# T-25: Cockpit refuses requests from other web pages

**Type:** bug
**Parent:** review-fixes
**Requirements:** R6.2, R6.3
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** host/cockpit.py, host/tests/test_cockpit.py
**Proof:** `make test` runs `host/tests/test_cockpit.py`: a `text/plain` POST to `/api/cmd` is refused (415), a POST with `Origin: http://evil.example` is refused (403), a request with `Host: evil.example:8080` is refused on every route (403), and the cockpit page's own `fetch` calls (`application/json`, same origin) still drive the car
**Step:**
**Base:**
**Baseline:**

**What to build:** Any web page the operator has open can POST `{"cmd":"DRIVE 15"}` to `http://127.0.0.1:8080/api/cmd` as `text/plain` (a "simple" request with no CORS preflight), and the cockpit runs it (review 2026-12-12, reproduced). A DNS-rebinding page can also read `/api/stream`. Only the cockpit page itself may drive: POST bodies must be `application/json`; an `Origin` header, when present, must be `http://127.0.0.1:<port>` or `http://localhost:<port>`; the `Host` header must be one of those two on every route.

- [ ] POST `/api/cmd` and `/api/chat` with a content type other than `application/json` -> 415, nothing sent to the target
- [ ] POST with a foreign `Origin` -> 403, nothing sent to the target
- [ ] Any route with a foreign `Host` -> 403 (blocks DNS rebinding of `/api/stream`)
- [ ] Same-origin requests from `cockpit.html` and from `curl` without an `Origin` header keep working
- [ ] Regression test seen red on the old code; `make test` passes

## Test plan (added by /dev:implement-ticket)

## Result
