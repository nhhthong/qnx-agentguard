# T-27: LLM name lookup counts against the request deadline

**Type:** bug
**Parent:** review-fixes
**Requirements:** R4.5
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #69
**New infrastructure:** none
**Files:** target/core/llm_http.c, target/core/llm_http.h, target/tests/test_core.c
**Proof:** `make test` runs a `test_core.c` case with a resolver seam that blocks for 3 s and a 1 s timeout: `llm_http_chat` returns the timeout error within about 1.2 s and frees everything (ASan clean)
**Step:** close
**Base:** a3f5b3e
**Baseline:** green: `make test` -> 1069 checks, 0 failures; 229 passed, 1 skipped

**What to build:** `tcp_connect` calls `getaddrinfo` before the deadline applies (llm_http.c, about line 292; the comment there admits it). A slow or dead resolver can hold the CHAT, and `chat_mu`, far past `timeout_s`, so every later CHAT gets "agent busy". Make the whole request, name lookup included, finish by the deadline. Recommended shape: resolve in a helper thread and wait for it with the deadline; on timeout the helper frees its own result when it ends.

- [x] A lookup that does not finish by the deadline returns `LLM_ERR_TIMEOUT` on time
- [x] No leak or use-after-free when the lookup finishes after the deadline (ASan and TSan clean)
- [x] A normal lookup still connects (existing transport tests pass)
- [x] `make test`, `make test-tsan` and `make qnx-check` pass

## Test plan (added by /dev:implement-ticket)

Tier: full (a hung CHAT holds `chat_mu`, every later CHAT gets "agent busy")
Seams: `llm_http_resolve` (the lookup the helper thread runs; getaddrinfo when NULL); local one-shot HTTP server in `test_core.c`
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Lookup hangs 10 s, timeout 1 s -> ETIMEDOUT "timeout:" in 0.9-2 s, late result freed | unit | `test_llm_lookup_deadline` (ASan/LSan at exit) | ticket criteria 1, 2 |
| Quick lookup still connects; failed lookup is still "dns:" | unit | `test_llm_lookup_in_time` | ticket criterion 3 |
| A resolver that never answers: 4 hung lookups at most, the 5th fails at once; the cap frees again | unit | `test_llm_lookup_pending_cap` | review (Impact), D-21 |
| No race between caller and helper | tsan | `make test-tsan` | ticket criterion 2 |

Not applicable:
- a real slow DNS server: the seam replaces only the lookup call, the rest of the path is the real one

## Result

Goal: the whole LLM request, name lookup included, ends by `timeout_s`.

What changed:
- `target/core/llm_http.c`: the lookup runs in a detached helper thread; the caller waits on a pipe with the deadline and returns `LLM_ERR_TIMEOUT` when it passes. A refcounted `lookup_t` is freed by whoever lets go last; the helper writes to the pipe only while the caller still waits. At most 4 abandoned lookups may still run; beyond that a request fails at once with `dns: earlier name lookups still pending` (D-21). Pipe ends are close-on-exec.
- `target/core/llm_http.h`: test seam `llm_http_resolve`; comments say the deadline covers the lookup.
- `docs/SPEC.md` "LLM client và vòng tool": the deadline line now names the lookup (outside the ticket's file list; the spec said otherwise).
- `target/tests/test_core.c`: 3 tests.

Proof (run in this session on the current code):
- `make test` -> `1091 checks, 0 failures`, `229 passed, 1 skipped`; `make test-tsan` -> `1091 checks, 0 failures`; `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: the deadline test on the old code (seam called inline) -> 2 failures (took about 10 s); the cap test with the cap raised to 1000 -> 3 failures.
- Verdict: VERIFIED

Review (`dev:review-code`, Standards, Spec, Impact, Adversary inputs): Act on: SPEC deadline line out of date -> fixed. Consider (taken): hung lookups could pile up one thread per request with a resolver that never answers -> cap of 4, test added; pipe ends inherited by the probe's shell -> close-on-exec; deadline test bound 1.2 s too tight under sanitizers -> 2 s; no QNX marker -> `verify on QNX` on getaddrinfo in a detached thread; pipe or thread failure reported as a bare `dns:` -> message says which. Noted: a lookup that finishes just after the deadline is used and the connect then times out; EAI_SYSTEM's errno stays 0 as before; one thread unlocks the mutex the other then destroys (POSIX allows it). Adversary stress: 8 threads x 6 calls at the deadline edge and 6 hung lookups: no ASan, LSan or TSan report, fds and threads back to start.

Verify on QNX: `getaddrinfo` from a detached thread (marker in llm_http.c). Owner: one CHAT against the real LLM endpoint still answers.

Applied: implement-ticket, test-plan, review-code (Standards, Spec, Impact, Adversary inputs)
skip: none
