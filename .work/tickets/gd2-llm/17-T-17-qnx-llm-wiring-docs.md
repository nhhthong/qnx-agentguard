# T-17: QNX wiring of the LLM and README mock disclosure

**Type:** task
**Parent:** gd2-llm
**Requirements:** R2.5, R7.5, R4.5
**Blocked by:** T-11, T-15, T-16
**Status:** in-review
**Tracker:** #35
**New infrastructure:** none
**Files:** target/qnx/agentd.c, Makefile, target/tests/qnx_stubs/, README.md
**Proof:** `make test` and `make qnx-check` pass with the new core files; `grep "verify on QNX"` finds tags on regcomp, the OpenSSL link and the mock-flag check; README result tables still read `pending`
**Step:** deliver
**Base:** main @ 8ffeb98
**Baseline:** `make test`: 1050 checks, 0 failures; 54 passed. `make qnx-check` ok

**What to build:** Link the new core files and TLS into the qcc `agentd` build, load conf and manifest in `target/qnx/agentd.c`, and state in the README that the mock is not an LLM, that TCP has no auth and that QEMU forwards to 127.0.0.1 only.

- [x] Every unverifiable QNX call or link flag is tagged `/* verify on QNX */` and listed for the owner
- [x] README says any video or submission that uses the mock says so
- [x] No result tables are filled

## Test plan (added by /dev:implement-ticket)

Tier: light (build wiring and docs; no runtime code changes).
- `make agentd-link-check` (run by `make qnx-check`, so CI): links the portable files of the qcc `agentd` build (`AGENTD_SRC` minus `target/qnx/`) on the host with the same TLS define and libs. Seen red with `llm_http.c` dropped from `AGENTD_SRC` (`undefined reference to llm_http_chat`), green with it.
- `make qnx-check`: verify tags still pass; `grep "verify on QNX"` finds regcomp (`manifest.c`), the OpenSSL link (Makefile), the CA store (`llm_http.c`) and the mock-flag check (`agentd.c`).
- README: result tables read `pending`; mock disclosure and the spec's limits present.

## Result

Branch `feature/35_qnx-llm-wiring`. Goal: the qcc `agentd` build links the real LLM transport with TLS, and the README states the mock disclosure and the limits.

- Makefile: `llm_http.c` added to `AGENTD_SRC`; qcc `agentd` gets `-DAG_HAVE_TLS` and `AGENTD_LIBS = -lssl -lcrypto` (tagged `verify on QNX`); new `agentd-link-check` target, run by `qnx-check`.
- `target/tests/agentd_link_main.c`: stand-in `main` for the host link.
- `target/core/llm_http.c`: `verify on QNX` tag on the CA store (ca_file default, OpenSSL default paths).
- `target/qnx/agentd.c` already loads llm.conf, key and manifest (T-13/T-15) and tags the mock flag; no change.
- `README.md` (new, minimal; gd4-docs owns the full one): overview, disclaimer, quick start, mock is not an LLM and any video or submission that uses it says so, results tables `pending`, limitations from the spec (TCP 7777 no auth, QEMU forwards to 127.0.0.1 only, key in RAM, layer 1 in-process, keepalive, 1-D model, aarch64le build-only, simulator isolates nothing).
- `target/tests/qnx_stubs/`: no change needed (the new files are portable).

Verify on QNX for the owner: OpenSSL 3 libs in the SDP and on the image (`-lssl -lcrypto`); the CA bundle at `/data/agentguard/ca-bundle.crt` (or OpenSSL default paths); `MSG_NOSIGNAL` and the OpenSSL 3 calls in `llm_http.c`; regcomp/regexec in `manifest.c`; agentd (uid 1001) reads the mock flag, llm.key and manifest under the ability lock.

## Review tier
Standards + Spec only: wiring and docs. Fixes ride in this ticket's PR.
