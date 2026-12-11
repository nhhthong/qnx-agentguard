# T-21: Host scripts: setup, SDP check, image, QEMU, deploy and put-key

**Type:** task
**Parent:** gd3-host-bench
**Requirements:** R9.1, R9.4, R9.5
**Blocked by:** T-18, T-20
**Status:** ready
**Tracker:** pending (issue not created yet)
**New infrastructure:** none
**Files:** scripts/setup-host.sh, scripts/setup-cloud.sh, scripts/install-sdp.sh, scripts/build-image.sh, scripts/run-qemu-user.sh, scripts/deploy.sh, scripts/put-key.sh, host/tests/test_scripts.py
**Proof:** `make test` runs `host/tests/test_scripts.py`: every script passes `bash -n` and prints usage with `-h`; put-key.sh reads the key with echo off and sends it over ssh stdin (never on a command line, in a file on the host or in a log); run-qemu-user.sh forwards only 127.0.0.1:2222 and 127.0.0.1:7777; deploy.sh copies the files the spec lists and ends with demo screen 1 `--no-llm`
**Step:**
**Base:**
**Baseline:**

**What to build:** The owner's path from a fresh WSL2 to a running target: `setup-host.sh` (apt, Python venv, SSH key, KVM warning), `setup-cloud.sh` (the short cloud setup from the spec), `install-sdp.sh` (checks qcc for x86_64 and aarch64le and mkqnximage), `build-image.sh` (mkqnximage with the spec's flags and the snippets), `run-qemu-user.sh` (user-mode network, 2 vCPU, 1 GB, KVM when present, NIC from `QEMU_NIC`), `deploy.sh` (`make qnx`, stop, copy binaries, manifest, llm.conf or the example, CA bundle and target scripts, start, screen 1) and `put-key.sh` (key to `/data/agentguard/llm.key` 0400 owner 1001:1100, restart agentd). Written and syntax-checked on the cloud; running them needs QNX SDP, QEMU and KVM (owner, O-3 and O-5).

- [ ] Each `mkqnximage` flag and snippet name carries a `verify on QNX` comment (R12.6)
- [ ] The key never appears on a command line, in a host file, in a log or in script output
- [ ] Port forwards bind 127.0.0.1 only

## Test plan (added by /dev:implement-ticket)

## Result
