# T-11: LLM HTTP/TLS transport with a probe binary

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R4.5
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #29
**New infrastructure:** none (OpenSSL already links on the host)
**Files:** target/core/llm_http.{h,c}, target/tests/llm_probe.c, host/tests/test_transport.py, Makefile
**Proof:** `make test` runs `test_transport.py`: the probe against a local Python HTTPS server (self-signed `localhost`) and an HTTP server returns the body for Content-Length, chunked and close-delimited replies; untrusted CA and wrong host give a `tls` error with 0 bytes received by the server; a stalled server fails at `timeout_s`; a body over 1 MiB is refused; a base_url path prefix is added once
**Step:** deliver
**Base:** f9df000 (main)
**Baseline:** `make test` green at f9df000: test_core 432 checks, 0 failures; pytest 19 passed

**What to build:** The HTTP/1.1 client over a POSIX socket and OpenSSL (TLS >= 1.2, `SSL_VERIFY_PEER`, SNI, `SSL_set1_host`, one deadline for connect + send + receive, 1 MiB cap, `Connection: close`, Content-Length, chunked or close-delimited), exercised by a small probe binary. `tls=off` works for http endpoints. The riskiest piece of the epic, so it goes first.

- [x] TLS verifies peer and hostname; an untrusted CA or a wrong host fails with a `tls` error before any request byte is sent
- [x] Content-Length, chunked and close-delimited replies are read; a body over 1 MiB is refused; a stall ends at the deadline
- [x] The path prefix of `base_url` is added once; `tls=off` reaches an http server
- [x] Portable C11 in `target/core` (OpenSSL only under `AG_HAVE_TLS`); no key handling here

## Test plan (added by /dev:implement-ticket)

Tier: full (new network and TLS code, the riskiest piece of gd2).

| Risk | Proof |
| --- | --- |
| URL split wrong, prefix doubled or lost, header injection via URL | `test_core.c` `test_llm_url`: scheme, host, port, prefix with and without trailing `/`, CR/LF, bad port rejected |
| Response parser misreads framing, overflows or accepts > 1 MiB | `test_core.c` `test_llm_parse` (under ASan/UBSan): Content-Length, chunked with extensions and trailers, close-delimited, truncated, malformed chunk size, over-cap body |
| TLS accepts an untrusted CA or a wrong host, or sends the request first | `test_transport.py`: untrusted CA and `127.0.0.1` against a `localhost` cert give `error tls`, server read 0 application bytes |
| Good TLS path, framing over a real socket | `test_transport.py`: `https://localhost` with the right CA returns Content-Length, chunked and close-delimited bodies |
| Deadline not enforced | `test_transport.py`: server that accepts and stalls (plain and during TLS handshake) fails with `error timeout` near `timeout_s` |
| Body cap | `test_transport.py`: 1 MiB + 1 body refused (`too_large`) for Content-Length, chunked and close-delimited; exactly 1 MiB accepted |
| Prefix and `tls=off` | `test_transport.py`: `http://127.0.0.1:p/v1` + `/chat/completions` hits `/v1/chat/completions`; scheme/tls mismatch refused before connect |
| Portable core | `make qnx-check` unchanged; `llm_http.c` also syntax-checked without `AG_HAVE_TLS` |

## Result
Branch `feature/29_llm-http-transport`. `make test`: test_core 486 checks, 0 failures (was 432); pytest 36 passed (was 19; 17 new in `test_transport.py`). `make qnx-check` and `scripts/check-secrets.sh` clean.

- Transport API in `target/core/llm_http.h`: `llm_http_post(cfg, path, extra_headers, body, body_len, &resp)` and the tool-loop shaped `int llm_http_chat(void *ctx, const char *request_json, char **response_json, int *http_code, char *err, size_t errlen)` (same shape as `llm_fn` in T-14's `mock_llm.h`, not included to avoid a branch conflict); ctx is an `llm_http_ctx_t { llm_http_cfg_t cfg; const char *extra_headers; }`. Non-200 replies return 0 with the body, for T-15's `error.message`.
- TLS failure sends 0 request bytes: untrusted CA (`self-signed certificate`) and `127.0.0.1` against a `localhost` cert (`IP address mismatch`) both end with `error tls:`, server read 0 application bytes. Mutation check: with `SSL_set1_host` removed the wrong-host test fails; with `SSL_VERIFY_NONE` the post-handshake `SSL_get_verify_result` check still refuses the untrusted CA.
- Decision D-13: the `base_url` scheme must match `tls` (https with on, http with off), else `url` error before connect.
- Limits: `getaddrinfo` is outside the deadline (blocking resolver); chunked framing overhead counts against a 64 KiB slack, so a 1 MiB body in tiny chunks could be refused as too large. `SSL_OP_IGNORE_UNEXPECTED_EOF` is set so servers that close without close_notify work; Content-Length/chunked framing still detects truncation, a close-delimited body cannot.
- The request buffer is not wiped yet: T-16 owns that and its test.
- verify on QNX: OpenSSL 3 on QNX SDP 8.0 (`SSL_get0_peer_certificate`, `SSL_OP_IGNORE_UNEXPECTED_EOF`), `-lssl -lcrypto -lsocket` link for agentd (T-17), CA bundle path, `MSG_NOSIGNAL` (fallback 0, agentd ignores SIGPIPE).

Review (/review-code, after merge; Standards, Spec, Adversary opus):
- Fixed: a reply of many tiny TLS records kept the client busy for about 46 s at timeout_s=3 (the deadline was checked only while waiting): now checked on every read, the same run ends at 3.00 s; conflicting Content-Length, Transfer-Encoding other than plain `chunked`, Content-Length together with chunked, and a NUL in the head are refused; extra_headers must be whole `Name: value\r\n` lines (no smuggled second request); TLS read/write failures no longer claim an errno; `verify on QNX` tags on the OpenSSL 3 calls and MSG_NOSIGNAL.
- Noted: a body under 1 MiB in very small chunks can exceed the raw cap (fails closed); `getaddrinfo` is outside the deadline; a truncated close-delimited TLS body is accepted (SSL_OP_IGNORE_UNEXPECTED_EOF, documented); synthesized errnos in `llm_http_chat` are category codes, not measurements; the request buffer wipe belongs to T-16.
