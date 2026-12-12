# T-27: LLM name lookup counts against the request deadline

**Type:** bug
**Parent:** review-fixes
**Requirements:** R4.5
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** target/core/llm_http.c, target/core/llm_http.h, target/tests/test_core.c
**Proof:** `make test` runs a `test_core.c` case with a resolver seam that blocks for 3 s and a 1 s timeout: `llm_http_chat` returns the timeout error within about 1.2 s and frees everything (ASan clean)
**Step:**
**Base:**
**Baseline:**

**What to build:** `tcp_connect` calls `getaddrinfo` before the deadline applies (llm_http.c, about line 292; the comment there admits it). A slow or dead resolver can hold the CHAT, and `chat_mu`, far past `timeout_s`, so every later CHAT gets "agent busy". Make the whole request, name lookup included, finish by the deadline. Recommended shape: resolve in a helper thread and wait for it with the deadline; on timeout the helper frees its own result when it ends.

- [ ] A lookup that does not finish by the deadline returns `LLM_ERR_TIMEOUT` on time
- [ ] No leak or use-after-free when the lookup finishes after the deadline (ASan and TSan clean)
- [ ] A normal lookup still connects (existing transport tests pass)
- [ ] `make test`, `make test-tsan` and `make qnx-check` pass

## Test plan (added by /dev:implement-ticket)

## Result
