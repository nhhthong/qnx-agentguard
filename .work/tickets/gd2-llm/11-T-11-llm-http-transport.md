# T-11: LLM HTTP/TLS transport with a probe binary

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R4.5
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** #29
**New infrastructure:** none (OpenSSL already links on the host)
**Files:** target/core/llm_http.{h,c}, target/tests/llm_probe.c, host/tests/test_transport.py, Makefile
**Proof:** `make test` runs `test_transport.py`: the probe against a local Python HTTPS server (self-signed `localhost`) and an HTTP server returns the body for Content-Length, chunked and close-delimited replies; untrusted CA and wrong host give a `tls` error with 0 bytes received by the server; a stalled server fails at `timeout_s`; a body over 1 MiB is refused; a base_url path prefix is added once
**Step:**
**Base:**
**Baseline:**

**What to build:** The HTTP/1.1 client over a POSIX socket and OpenSSL (TLS >= 1.2, `SSL_VERIFY_PEER`, SNI, `SSL_set1_host`, one deadline for connect + send + receive, 1 MiB cap, `Connection: close`, Content-Length, chunked or close-delimited), exercised by a small probe binary. `tls=off` works for http endpoints. The riskiest piece of the epic, so it goes first.

- [ ] TLS verifies peer and hostname; an untrusted CA or a wrong host fails with a `tls` error before any request byte is sent
- [ ] Content-Length, chunked and close-delimited replies are read; a body over 1 MiB is refused; a stall ends at the deadline
- [ ] The path prefix of `base_url` is added once; `tls=off` reaches an http server
- [ ] Portable C11 in `target/core` (OpenSSL only under `AG_HAVE_TLS`); no key handling here

## Test plan (added by /dev:implement-ticket)

## Result
