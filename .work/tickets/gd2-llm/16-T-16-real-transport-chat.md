# T-16: Real transport in CHAT, request shape, key hygiene and test_tls.py

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R4.6, R4.8, R10.3
**Blocked by:** T-11, T-15
**Status:** ready
**Tracker:** #34
**New infrastructure:** none
**Files:** target/core/agentd_core.c, target/core/llm_http.c, host/tests/test_tls.py, host/tests/conftest.py
**Proof:** `make test` runs `test_tls.py`: good run makes 2 requests to `/v1/chat/completions` with the spec body and a Bearer header; untrusted CA and wrong host give a `tls` error and the server saw 0 bytes; a wrong key gives a reply containing `Authentication`; in all four the fake key is absent from the TCP reply, `EVENTS 100` and agsim stderr; a unit test shows the request buffer zeroed after send
**Step:**
**Base:**
**Baseline:**

**What to build:** Plug the HTTP transport into the loop with the spec's request shape (`model`, `messages`, `tools`, `tool_choice: auto`, `temperature`, `stream: false`, English system prompt), wipe the request buffer after send, and prove the key never leaks. A fake HTTPS server and a fake key are used; no real endpoint (O-4 is owed).

- [ ] Request body and headers match the spec
- [ ] The four `test_tls.py` cases pass
- [ ] The key is absent from log, events and TCP replies in all four

## Test plan (added by /dev:implement-ticket)

## Result

## Review tier
Full (5 axes): touches the key, the network and locking. Use the safety checklist in docs/agents/workflow.md. Fixes ride in this ticket's PR.
