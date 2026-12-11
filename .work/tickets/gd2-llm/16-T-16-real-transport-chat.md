# T-16: Real transport in CHAT, request shape, key hygiene and test_tls.py

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R4.6, R4.8, R10.3
**Blocked by:** T-11, T-15
**Status:** in-review
**Tracker:** #34
**New infrastructure:** none
**Files:** target/core/agentd_core.c, target/core/agentd_core.h, target/core/llm_http.c, target/core/llm_http.h, target/tests/test_core.c, host/tests/test_tls.py, host/tests/conftest.py, host/tests/test_sim.py, CLAUDE.md
**Proof:** `make test` runs `test_tls.py`: good run makes 2 requests to `/v1/chat/completions` with the spec body and a Bearer header; untrusted CA and wrong host give a `tls` error and the server saw 0 bytes; a wrong key gives a reply containing `Authentication`; in all four the fake key is absent from the TCP reply, `EVENTS 100` and agsim stderr; a unit test shows the request buffer zeroed after send
**Step:** deliver
**Base:** b432e7c
**Baseline:** green (`make test`: 1035 checks, 0 failures; 43 pytest passed)

**What to build:** Plug the HTTP transport into the loop with the spec's request shape (`model`, `messages`, `tools`, `tool_choice: auto`, `temperature`, `stream: false`, English system prompt), wipe the request buffer after send, and prove the key never leaks. A fake HTTPS server and a fake key are used; no real endpoint (O-4 is owed).

- [x] Request body and headers match the spec
- [x] The four `test_tls.py` cases pass
- [x] The key is absent from log, events and TCP replies in all four

## Test plan (added by /dev:implement-ticket)

Tier: full (the key, the network; severe: a leak grants access to the owner's LLM account)
Seams:
- `agentd_agent_setup(..., mock=0, ...)` and `agentd_handle("CHAT ...")` (C)
- `llm_http_post` and its test hook `llm_http_after_send` (C)
- agsim over TCP (`CHAT`, `EVENTS 100`) with `-c <conf>` against a local fake HTTPS API (Python)
Baseline: `make test` at Base: green

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Real conf + key gives a ready agent with the conf's model | unit | `test_agent_setup` | spec "Cấu hình LLM", startup step 3 |
| HTTP request buffer is all zero after send, header was on the wire | unit | `test_llm_request_wiped` | spec l.240 "Buffer chứa request được xóa về 0 sau khi gửi" |
| Good run: 2 requests to `/v1/chat/completions`, Bearer header, spec body, tool executed, text reply | integration | `test_tls.py::test_good_run` | spec l.240, l.472 |
| Untrusted CA: `tls` error, server saw 0 app bytes | integration | `test_tls.py::test_untrusted_ca` | spec l.472 |
| Wrong host: `tls` error, server saw 0 app bytes | integration | `test_tls.py::test_wrong_host` | spec l.472 |
| Wrong key: error contains `Authentication`, key echoed by the server is masked | integration | `test_tls.py::test_wrong_key` | spec l.472, l.243 |
| Key absent from the TCP reply, `EVENTS 100` and agsim stderr in all four | integration (canary) | each `test_tls.py` case | spec l.245 R4.8 |

Not applicable:
- load / benchmark: no number in the spec for the LLM path
- QNX run: no qcc here; T-17 links the transport into `agentd`

## Result

Goal: CHAT without `-m` talks to the real LLM endpoint with the spec request, and the key never leaves the process.

What changed:
- `agentd_agent_setup` (no mock) plugs `real_llm`: `llm_http_chat` on the conf's endpoint, model from the conf, `Authorization: Bearer <key>` built on the stack per request only when there is a key, then zeroed.
- `llm_http_post` zeroes the request buffer right after the send (and at the end on every path), and the received bytes; `llm_http_after_send` is a test-only seam. `chat_loop` zeroes the request JSON and the reply.
- Review fixes (all reachable only once the real transport is plugged): the key is masked in the parsed tool arguments before layer 1 quotes them (I-5), also in its JSON-escaped form (I-6); a reply with trailing bytes or a raw NUL is refused (I-7); a simulated restart bumps `stop_gen`, so an in-flight CHAT drives no more (I-8). Fixes F-1..F-4.
- Shared canary `assert_no_secret` (any 8-character piece of the key, raw and JSON-decoded) in `host/tests/conftest.py`; hostile-input cases in `test_tls.py`. CLAUDE.md rule table rows updated.
- `test_sim.py::test_real_llm_not_plugged` asserted the pre-T-16 state; replaced by `test_real_llm_plugged`.

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `54 passed`; `make test-tsan` -> `1050 checks, 0 failures`, no ThreadSanitizer report; `make qnx-check` -> `check-verify-tags: ok`; `scripts/check-secrets.sh` -> `check-secrets: clean`.
- Seen red: `test_tls.py` 4 failed against Base `agentd_core.c`; `test_wrong_key` failed with the 401 mask removed; `test_llm_request_wiped` failed before the wipe; the 6 hostile/crash cases failed before F-1..F-4 (key pieces leaked, trailing-byte replies executed `set_cruise`, `target_v` 8 after crash_self).
- Adversary probes rerun on the fixed code: no key piece in CHAT, EVENTS or stderr; trailing bytes and raw NUL refused; TELEM after crash_self `target_v 0, keepalive False`.
- "Server saw 0 bytes" (SPEC l.472) is read as 0 application bytes: the TLS ClientHello always reaches the server.

Verdict: VERIFIED

Pre-existing: none red at Base. `real2.log` is tracked at the repo root since T-7 (a stray shell log); left alone.

Decisions:
- ASK: workflow.md names branch `feature/34_real-transport-chat`, the session is bound to `claude/project-thread-whqdyr` -> committed on the session branch; the owner picks the PR branch before push.
- ASK: push and PR -> not done: the owner asked to approve pushing first.

Follow-ups:
- T-17: `make qnx` no longer links `agentd` until `llm_http.c`, `-DAG_HAVE_TLS` and `-lssl -lcrypto` join `AGENTD_SRC` (shown with a gcc copy of the link). Verify on QNX: OpenSSL link, default CA store when `ca_file` is empty.
- Consider: `safe_copy` masks the whole key only; a provider echoing part of it (`tk-849e...`) passes. `start_agsim` in conftest repeats `run_agsim` in test_sim.py.
- I-4 still holds: a CHAT holds `chat_mu` up to `timeout_s x (max_tool_calls + 1)`.

Applied: session-progress/state.mts, test-plan (PROOF.md), test-tdd loop, review-code (Standards, Spec, Impact via review-impact, Adversary inputs + failure on opus), review findings judged per JUDGMENT.md
skip: review-pr: no PR opened (push waits on the owner)

## Review tier
Full (5 axes): touches the key, the network and locking. Use the safety checklist in docs/agents/workflow.md. Fixes ride in this ticket's PR.
