## Tickets
- F1 | TLS handshake spike: self-signed local server, verify peer, SSL_set1_host, deadline | spike | Requirements: R4.5 | Blocked by: none | Files: /tmp scratch, .work/notes.md | Proof: scratch program fails on wrong CA and wrong host, passes on right one | Assumes: OpenSSL dev headers on host
- F2 | llm.conf parser and base_url split (scheme, host, port, path prefix) | feature | Requirements: R2.7 | Blocked by: none | Files: target/core/llm_conf.{h,c}, target/tests/test_core.c | Proof: make test (defaults, comments, bad line, http/https, port, prefix) | Assumes: Makefile can add core sources
- F3 | Manifest loader, schema-subset validator, config/manifest.json (4 tools) | feature | Requirements: R2.6 | Blocked by: none | Files: target/core/manifest.{h,c}, config/manifest.json, target/tests/test_core.c | Proof: make test (valid, range, required, extra property, type, pattern, enum, maxLength; duplicate name, unknown action rejected) | Assumes: regcomp available in qcc
- F4 | Mock LLM, fixed rule table, model `mock` | feature | Requirements: R7.4 | Blocked by: none | Files: target/core/mock_llm.{h,c}, target/tests/test_core.c | Proof: make test (one case per rule row, tool-role reply, error reply) | Assumes: LLM function signature (request JSON in, response JSON out, error out) is set here and reused by F7
- F5 | Tool loop in agentd_core: request shape, system prompt, layer-1 order, budget, 6-turn history, decisions, `tool` events; CHAT wired with an injected LLM function | feature | Requirements: R2.5, R4.6, R4.7 | Blocked by: F2, F3, F4 | Files: target/core/agentd_core.{c,h}, target/tests/test_core.c | Proof: make test (executed, rejected, denied, failed, budget, HTTP 500 text, history, events) | Assumes: backend table already has drive/estop/telem
- F6 | agsim and agentd load conf + manifest; mock via `-m` or /data/agentguard/mock; load failure gives "agent unavailable: <why>" | feature | Requirements: R2.7, R7.4, R7.5 | Blocked by: F5 | Files: target/sim/agsim.c, target/qnx/agentd.c, config/sim.conf, host/tests/test_sim.py | Proof: make test (CHAT reaches 8 m/s, out of range rejected, deny event, bad conf keeps PING, model `mock`); make qnx-check | Assumes: *.key and secrets/ already git-ignored
- F7 | HTTP/1.1 client over socket + OpenSSL: Content-Length, chunked, close, 1 MiB cap, one deadline, buffer wipe, key read into RAM, no key in log/event/reply | feature | Requirements: R4.5, R4.6, R4.8 | Blocked by: F1, F2, F5 | Files: target/core/llm_http.{h,c}, target/tests/test_core.c, Makefile | Proof: make test (loopback fake server: Host, Authorization, Content-Length, prefix once; chunked, truncated, garbage, oversize, stall) | Assumes: portable core may use POSIX sockets
- F8 | test_tls.py: local HTTPS fake API, 4 cases, key never in reply | feature | Requirements: R10.3, R4.5, R4.8 | Blocked by: F6, F7 | Files: host/tests/test_tls.py, host/tests/conftest.py | Proof: make test (good, untrusted CA, wrong hostname with 0 bytes seen, bad key "Authentication") | Assumes: openssl CLI makes the cert
- F9 | qcc build links TLS transport; README states mock use | task | Requirements: R4.5, R7.5 | Blocked by: F7 | Files: Makefile, target/qnx/agentd.c, README.md | Proof: make qnx-check; scripts/check-secrets.sh clean; result tables "pending" | Assumes: qcc not available, so list `verify on QNX` spots for owner

## Assumptions
- Real-key run (M7) is outside this plan (O-4).
- Tool-call arguments arrive as JSON strings.
- R2.5 QEMU 127.0.0.1 forwarding is existing deployment config, only checked in F6.

## Considered and rejected
- Transport first: needs fake server and TLS before any visible CHAT; mock-first gives a runnable CHAT sooner.
- Separate decision-values ticket: the loop produces them, so they live in F5.
- Splitting HTTP from TLS: one code path; the TLS risk is isolated as spike F1.
