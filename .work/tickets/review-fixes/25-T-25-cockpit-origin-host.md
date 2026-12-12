# T-25: Cockpit refuses requests from other web pages

**Type:** bug
**Parent:** review-fixes
**Requirements:** R6.2, R6.3
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #67
**New infrastructure:** none
**Files:** host/cockpit.py, host/tests/test_cockpit.py
**Proof:** `make test` runs `host/tests/test_cockpit.py`: a `text/plain` POST to `/api/cmd` is refused (415), a POST with `Origin: http://evil.example` is refused (403), a request with `Host: evil.example:8080` is refused on every route (403), and the cockpit page's own `fetch` calls (`application/json`, same origin) still drive the car
**Step:** close
**Base:** 97c251a
**Baseline:** green: `make test` -> 1050 checks, 0 failures; 219 passed, 1 skipped

**What to build:** Any web page the operator has open can POST `{"cmd":"DRIVE 15"}` to `http://127.0.0.1:8080/api/cmd` as `text/plain` (a "simple" request with no CORS preflight), and the cockpit runs it (review 2026-12-12, reproduced). A DNS-rebinding page can also read `/api/stream`. Only the cockpit page itself may drive: POST bodies must be `application/json`; an `Origin` header, when present, must be `http://127.0.0.1:<port>` or `http://localhost:<port>`; the `Host` header must be one of those two on every route.

- [x] POST `/api/cmd` and `/api/chat` with a content type other than `application/json` -> 415, nothing sent to the target
- [x] POST with a foreign `Origin` -> 403, nothing sent to the target
- [x] Any route with a foreign `Host` -> 403 (blocks DNS rebinding of `/api/stream`)
- [x] Same-origin requests from `cockpit.html` and from `curl` without an `Origin` header keep working
- [x] Regression test seen red on the old code; `make test` passes

## Test plan (added by /dev:implement-ticket)

Tier: full (trust boundary: any web page in the operator's browser)
Seams: cockpit HTTP routes as a browser or curl sends them; the target's TELEM (`obstacle_m`, `target_v`) shows whether a request got through
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Non-JSON POST to /api/cmd and /api/chat -> 415, target unchanged | integration | `test_post_needs_json_content_type` (4 content types) | ticket criterion 1 |
| Foreign Origin -> 403 on POST and SSE, target unchanged | integration | `test_foreign_origin_403` | ticket criterion 2 |
| Foreign Host -> 403 on all 4 routes | integration | `test_foreign_host_403` | ticket criterion 3 |
| Page requests (127.0.0.1 and localhost, with Origin) and curl still drive | integration | `test_same_origin_still_drives` | ticket criterion 4 |

Not applicable:
- browser end-to-end: no browser in CI; the page's fetch already sends `application/json` (host/static/cockpit.html)

## Result

Goal: only the cockpit page itself can drive the car through the cockpit.

What changed:
- `host/cockpit.py`: `same_origin_only` ASGI wrapper around the app. Every HTTP route needs `Host` `127.0.0.1:<port>` or `localhost:<port>` (403 otherwise); an `Origin`, when present, must be `http://` + one of those (403); a POST must be `application/json` (415). Lifespan passes through. `make_app` takes the HTTP port (no default).
- `host/tests/test_cockpit.py`: 4 tests (10 cases); a forged request is judged by the target's `obstacle_m` and `target_v`, not only by the status code.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `229 passed, 1 skipped`; `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: the new tests against cockpit.py at Base -> 9 failed, 1 passed (`test_same_origin_still_drives` passes on both, as intended).
- Verdict: VERIFIED

Review (`dev:review-code`, Standards, Spec, Impact, Adversary inputs): Act on: `/api/chat` refusal was not proven to send nothing (Spec) -> tests now check `target_v`; the positive test changed state on the shared fixture (Spec) -> moved to a private agsim. Consider: forwarded ports or `http://[::1]:8080` are refused (Impact): the cockpit binds 127.0.0.1 only, so open it at `localhost:8080` or `127.0.0.1:8080`. Noted: docs/SPEC.md "Cockpit" does not describe the header rules (outside the ticket's files; said in the PR); `raw()` repeats part of `request()` in the tests. Dismissed: port-80 bare host (removed), `make_app` default port (removed). Adversary: no breakage in ~45 header variants (case, params, duplicates, `null` origin, trailing dot, IPv6, userinfo, HTTP/1.0 without Host, absolute-form target).

Verify on QNX: none (host-side only). Owner: load the cockpit once in the browser at `localhost:8080` before recording.

Applied: implement-ticket, test-plan, review-code (Standards, Spec, Impact, Adversary inputs)
skip: Adversary timing: no new concurrency or wait in the diff
