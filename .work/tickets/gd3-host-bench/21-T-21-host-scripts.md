# T-21: Host scripts: setup, SDP check, image, QEMU, deploy and put-key

**Type:** task
**Parent:** gd3-host-bench
**Requirements:** R9.1, R9.4, R9.5
**Blocked by:** T-18, T-20
**Status:** done
**Tracker:** #55
**New infrastructure:** none
**Files:** scripts/setup-host.sh, scripts/setup-cloud.sh, scripts/install-sdp.sh, scripts/build-image.sh, scripts/run-qemu-user.sh, scripts/deploy.sh, scripts/put-key.sh, host/tests/test_scripts.py
**Proof:** `make test` runs `host/tests/test_scripts.py`: every script passes `bash -n` and prints usage with `-h`; put-key.sh reads the key with echo off and sends it over ssh stdin (never on a command line, in a file on the host or in a log); run-qemu-user.sh forwards only 127.0.0.1:2222 and 127.0.0.1:7777; deploy.sh copies the files the spec lists and ends with demo screen 1 `--no-llm`
**Step:** close
**Base:** 56ba030
**Baseline:** `make test`: 1050 checks, 0 failures; 152 passed, 1 skipped

**What to build:** The owner's path from a fresh WSL2 to a running target: `setup-host.sh` (apt, Python venv, SSH key, KVM warning), `setup-cloud.sh` (the short cloud setup from the spec), `install-sdp.sh` (checks qcc for x86_64 and aarch64le and mkqnximage), `build-image.sh` (mkqnximage with the spec's flags and the snippets), `run-qemu-user.sh` (user-mode network, 2 vCPU, 1 GB, KVM when present, NIC from `QEMU_NIC`), `deploy.sh` (`make qnx`, stop, copy binaries, manifest, llm.conf or the example, CA bundle and target scripts, start, screen 1) and `put-key.sh` (key to `/data/agentguard/llm.key` 0400 owner 1001:1100, restart agentd). Written and syntax-checked on the cloud; running them needs QNX SDP, QEMU and KVM (owner, O-3 and O-5).

- [x] Each `mkqnximage` flag and snippet name carries a `verify on QNX` comment (R12.6)
- [x] The key never appears on a command line, in a host file, in a log or in script output
- [x] Port forwards bind 127.0.0.1 only

## Test plan (added by /dev:implement-ticket)

Tier: standard (Seen: yes, every script runs here against stand-ins for ssh, scp, make, qemu, mkqnximage, qcc, sudo, pip; Undone: yes; Contained: new scripts only; secrets: the key path gets its own adversary pass).
- All 7: `bash -n`, SPDX header, `-h` prints usage and runs nothing; every mkqnximage, qcc, slay, chown and SDP `source` line has a `verify on QNX` comment.
- put-key: the key reaches ssh's stdin byte for byte and is in no argv, output, host file or `bash -x` trace; empty, spaced, CR, non-ASCII, control and 511-character keys are refused before ssh; 510 characters is taken; remote command writes a fresh tmp file under umask 077, chown 1001:1100, chmod 0400 before mv, removes the tmp file on failure, restarts agentd; ssh failure reported.
- run-qemu-user: exactly two forwards, both 127.0.0.1; 2 vCPU, 1 GB; NIC default and `QEMU_NIC`; missing image refused.
- deploy: make, then stop, then copies, then start, then wait for agentd, then screen 1 `--no-llm`; file list, modes, llm.conf from host / kept on target / example; stop failure copies nothing; failure after stop says the target is stopped; an ssh error is not read as "no llm.conf".
- build-image: mkqnximage flags, run in output/image with the snippets copied, known_hosts removed, SDP sourced when needed, missing SSH key refused. install-sdp: both arches checked, one failing reported, missing SDP refused. setup-cloud and setup-host: apt, pip/venv, SSH key only when missing.

## Result

Goal: the owner's path from a fresh WSL2 to a running target, written and checked as far as the cloud allows.

What changed:
- `scripts/setup-host.sh`, `setup-cloud.sh`: apt packages, `.venv` with host/requirements.txt, `~/.ssh/id_ed25519` if missing, KVM warning with the `.wslconfig` fix.
- `scripts/install-sdp.sh`: sources `~/qnx800/qnxsdp-env.sh` (or `QNX_SDP`), compiles hello with qcc for x86_64 and aarch64le, checks `mkqnximage --help`; non-zero naming what failed.
- `scripts/build-image.sh`: copies image/local to output/image, runs mkqnximage with the spec's flags, removes output/known_hosts.
- `scripts/run-qemu-user.sh`: 2 vCPU, 1 GB, KVM when /dev/kvm is writable, user network with 127.0.0.1:2222 -> 22 and 127.0.0.1:7777 -> 7777 only, `QEMU_NIC` (virtio-net-pci).
- `scripts/deploy.sh`: make qnx, stop.sh (abort if it fails), binaries, manifest, target scripts, host CA bundle, llm.conf from config/llm.conf or the example, modes, start.sh, wait up to 10 s for agentd, screen 1 `--no-llm`. ssh with BatchMode and output/known_hosts (accept-new).
- `scripts/put-key.sh`: `read -rs`, key on ssh stdin only, stored 0400 1001:1100 via a tmp file and mv, agentd slain so the supervisor restarts it.
- Review fixes: xtrace turned off in put-key (adversary proved `bash -x` printed the key); keys agentd would reject (non-printable, 511+ characters) refused before sending; `ssh -T`, BatchMode; tmp key removed on target failure; deploy aborts when stop.sh fails and says the target is stopped when a later step fails; ssh error at the llm.conf check is an error, not "no file"; build-image and deploy source the SDP environment themselves; deploy waits for agentd before screen 1; ARCH knob removed (the QEMU image is x86_64); more `verify on QNX` tags (-kernel, IDE disk, --ssh-ident for root, host key kept across boots).

Proof (run in this session on the current code):
- `make test` -> `1050 checks, 0 failures`, `195 passed, 1 skipped` (pytest 73.6 s); `make qnx-check` -> exit 0; `scripts/check-secrets.sh` -> clean.
- Seen red: forward bound to all addresses -> `test_run_qemu_forwards_localhost_only` fails; key added to ssh argv -> `test_put_key_sends_key_on_stdin_only` fails; deploy without `--no-llm` -> `test_deploy` fails; mkqnximage flag comment removed -> `test_host_qnx_commands_carry_verify_tag[build-image.sh]` fails.

Verdict: VERIFIED against stand-ins on the cloud. Not run for real: needs QNX SDP 8.0 (O-3), QEMU with KVM (O-5) and the image.

Verify on QNX (owner): SDP env script name and what it sets; qcc target names gcc_ntox86_64 / gcc_ntoaarch64le; mkqnximage flags and snippet names; --ssh-ident gives root key login and the host key stays across boots; IFS and disk file names, `-kernel` boot, IDE disk, NIC; chmod/chown/slay forms on the target shell.

Pre-existing: none red at Base.

Decisions:
- ASK: deploy keeps a target's existing llm.conf when there is no config/llm.conf on the host -> so a redeploy does not reset a conf set on the target; the spec says only "llm.conf (or the example)".
- ASK: the default CA bundle is /etc/ssl/certs/ca-certificates.crt (Ubuntu), `CA_BUNDLE` to override.

Follow-ups:
- Noted: the echo-off of `read -rs` is checked only as text; the tests have no terminal (the adversary checked it by hand with a pty: echo restored after Ctrl-C).
- Noted: pytest is at about 74 s of the 100 s Makefile limit.

Applied: implement-ticket, test-plan (tier standard), review-code (Standards, Spec, Adversary), JUDGMENT.md
