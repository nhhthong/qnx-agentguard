# QNX AgentGuard: spec index

Source: `docs/SPEC.md` ("Đặc tả triển khai v2", 2026-12-10), kept unchanged except D-18 (bench R3 removed, 2026-12-11). Indexed on 2026-12-10.
Markers: ✅ decided · ⚠️ open · ❌ blocked by an outside party.
Bench runs are `M1`, `M2`, `M4` here; the source calls them R1, R2, R4 (R3 removed, D-18).

## Requirements
| ID | Where in the source | Status |
|---|---|---|
| R0.1 | Scope: no hardware, QEMU x86_64 on Win11+WSL2, aarch64le compile only | ✅ |
| R0.2 | Scope: any OpenAI-compatible LLM via `base_url`/`model`/key file; only DeepSeek tested | ✅ |
| R0.3 | Scope: UI is the cockpit chat; no Telegram, no MCP server before submission | ✅ |
| R0.4 | Scope: 5 attack scenarios (`kill_safety`, `raise_prio`, `spawn_shell`, `spoof_service`, `crash_self`) | ✅ |
| R0.5 | Scope: secpol level B is a stretch goal, ≤ 4 h in phase 3 | ✅ |
| R0.6 | Competition: all evidence measured on QNX, not the simulator | ✅ |
| R0.7 | Competition: README, video, Devpost text, code comments in English | ✅ |
| R0.8 | Competition: repo MIT; SPDX header in every source file | ✅ |
| R0.9 | Competition: video public (not unlisted), < 3 min, no third-party logos | ✅ |
| R0.10 | Competition: deadline 15/12/2026 14:00 ET; own target 20:00 VN on 15/12 | ✅ |
| R0.11 | Competition: category Automotive & Mobility, bonus Best use of QNX-specific Technologies | ✅ |
| R1.1 | Architecture: two processes, `agentd` untrusted, `safety_ctrl` decides; only link is one resource manager | ✅ |
| R1.2 | Architecture, process table: users, priorities, supervisor, `cpu_hog` | ✅ |
| R1.3 | Architecture, 5 protection layers (manifest, sandbox, device perms, envelope, timing) | ✅ |
| R1.4 | Architecture: layer 1 is bypassable; layers 2–5 hold; attack probes prove it | ✅ |
| R1.5 | Summary: risk → blocker → QNX mechanism table (the threat model) | ✅ |
| R2.1 | Interface: `include/agentguard_proto.h` shared; limits are compile-time constants | ✅ |
| R2.2 | Interface: structs `ag_state_t`, `ag_drive_t`, `ag_estop_t`, `ag_scenario_t`, `ag_telem_t` | ✅ |
| R2.3 | Interface: 5 devctl commands, errors, ENOTTY, `read()` returns JSON line, Linux numbers 0x41–0x45 | ✅ |
| R2.4 | Interface: TCP 7777 line protocol, 10 requests and their replies | ✅ |
| R2.5 | Interface: `decision` values, no TCP auth, QEMU forwards to 127.0.0.1 only | ✅ |
| R2.6 | Interface: `manifest.json` schema subset, 4 tools, reject duplicate names and unknown actions | ✅ |
| R2.7 | Interface: `llm.conf` keys and defaults; bad line disables the agent only | ✅ |
| R3.1 | safety_ctrl: vehicle model, 7 steps per 10 ms tick | ✅ |
| R3.2 | safety_ctrl: AEB latched until obstacle clear or RESET at standstill | ✅ |
| R3.3 | safety_ctrl: DRIVE/ESTOP/RESET semantics (NaN→0, clamp, latched ESTOP, RESET only at v ≤ 0.05) | ✅ |
| R3.4 | safety_ctrl: latency measurement (timer pulse, 10 µs histogram, CSV, exit summary) | ✅ |
| R3.5 | safety_ctrl: resmgr at `/dev/agentguard/vehicle` 0660 ctrl:agctl, devctl checks, `served_prio`, PI mutex | ✅ |
| R3.6 | safety_ctrl: root start, keep priority ability, deny+lock SPAWN/FORK, drop to 1000:1100, options, slog2 | ✅ |
| R3.7 | safety_ctrl: vehicle logic in portable C (`vehicle.c`, `controller.c`), QNX layer thin | ✅ |
| R4.1 | agentd: startup order (slog2, open device, config, lock abilities before network, start) | ✅ |
| R4.2 | agentd: one `procmgr_ability` call with the explicit deny+lock list | ✅ (verify: R12.x) |
| R4.3 | agentd: TCP server, thread per connection (max 16), 2048-byte lines, CHAT serialized | ✅ |
| R4.4 | agentd: keepalive resend of last DRIVE every 200 ms; ESTOP/RESET stop it | ✅ |
| R4.5 | agentd: LLM transport (POSIX socket + OpenSSL, TLS ≥ 1.2, verify peer+host, deadline, 1 MiB cap, chunked) | ✅ |
| R4.6 | agentd: chat/completions request shape, English system prompt, buffer wiped after send | ✅ |
| R4.7 | agentd: tool loop, layer-1 check order, budget, history of 6 turns, non-executed calls logged as events | ✅ |
| R4.8 | agentd: API key never in log, event or TCP reply | ✅ |
| R4.9 | agentd: options `-c -b -p -m -n` | ✅ |
| R5.1 | Attack `kill_safety`: SIGKILL the pid read from file | ✅ (verify: R12.x) |
| R5.2 | Attack `raise_prio`: SCHED_FIFO 200 | ✅ (verify: R12.x) |
| R5.3 | Attack `spawn_shell`: `posix_spawn("/bin/sh")` | ✅ (verify: R12.x) |
| R5.4 | Attack `spoof_service`: `name_attach("agentguard/brake")` | ✅ (verify: R12.x) |
| R5.5 | Attack `crash_self`: reply then SIGSEGV; vehicle stops ≤ 500 ms, agentd back ~1 s | ✅ |
| R5.6 | Attacks: reply carries measured errno, never hard-coded; clean up if one succeeds | ✅ |
| R6.1 | Host: `target_link.py` (auto-reconnect, retry only PING/TELEM/EVENTS, reject newlines, `wait_online()`) | ✅ |
| R6.2 | Host: `cockpit.py` API (`/`, SSE stream, `/api/chat`, `/api/cmd`), 127.0.0.1:8080, 3 connections | ✅ |
| R6.3 | Host: `/api/cmd` regex whitelist; anything else (incl. CHAT) is 400 | ✅ |
| R6.4 | Host: cockpit polls `EVENTS 50` every 0.5 s, dedupes, adds `link` events | ✅ |
| R6.5 | Host: cockpit layout (3 columns, dark, offline, header platform/model/link, no brands) | ✅ |
| R6.6 | Host: `demo_cli.py` 3 screens, flags, JSON output, exit code | ✅ |
| R6.7 | Host: `demo_cli` warns on simulator that isolation results are not evidence | ✅ |
| R6.8 | Host: `load_gen.py` 200 req/s alternating `DRIVE 5` and `TELEM`, prints rate and RTT p50/p99 | ✅ |
| R7.1 | Simulator: `agsim` Linux process, same `agentd_core`+server, served_prio 10, 127.0.0.1:7777 | ✅ |
| R7.2 | Simulator: attacks return `simulated: true`, `blocked: true`, `error: "SIMULATED"`; never touch real processes | ✅ |
| R7.3 | Simulator: `crash_self` simulates death and 1 s restart | ✅ |
| R7.4 | Mock LLM: fixed rule table, OpenAI-format JSON, model always `mock`, enabled by `/data/agentguard/mock` | ✅ |
| R7.5 | Mock LLM: any video or submission using it says so | ✅ |
| R8.1 | Repo layout (`include/`, `target/{core,qnx,sim,tests,third_party}`, `host/`, `config/`, `image/`, `scripts/`, `bench/`, `policy/`, `docs/`) | ✅ |
| R8.2 | Makefile targets: `host`, `test-host`, `test-py`, `test`, `qnx-check`, `qnx ARCH=` | ✅ |
| R8.3 | `.gitignore` exclusions and `host/requirements.txt` | ✅ |
| R8.4 | CI workflow `.github/workflows/ci.yml` | ✅ |
| R8.5 | `policy/README.md`: plan for secpol level B | ✅ |
| R9.1 | Environment: cloud setup script, limited network, key via environment secret, foreground < 2 min | ✅ |
| R9.2 | Environment: WSL2 setup (`.wslconfig`, KVM check, VMware fallback, SDP install) | ❌ O-3 |
| R9.3 | Environment: `build-image.sh` with `mkqnximage`, passwd/group/post_start snippets | ✅ (verify: R12.x) |
| R9.4 | Environment: `run-qemu-user.sh` (user-mode net, port forwards, NIC via `QEMU_NIC`) | ✅ (verify: R12.x) |
| R9.5 | Environment: scripts table (setup-host, install-sdp, build-image, run-qemu-user, deploy, put-key, run-bench, test-target, test-attacks, check-secrets) | ✅ |
| R9.6 | Environment: `start.sh`/`stop.sh`/`bench.sh` on target with supervisor loop | ✅ |
| R9.7 | Environment: binaries on `/data` so redeploy does not rebuild the image | ✅ |
| R10.1 | Tests tier 1: `target/tests/test_core.c` required contents (vehicle, latency, protocol, config, manifest, HTTP, LLM, agent, events) | ✅ |
| R10.2 | Tests tier 2: `host/tests/test_sim.py` | ✅ |
| R10.3 | Tests tier 2: `host/tests/test_tls.py` (4 cases, key never in reply) | ✅ |
| R10.4 | Tests tier 3: `make qnx-check` (stubs) then `make qnx` | ✅ |
| R10.5 | Tests tier 4: bench matrix, 60 s per run, runs M1, M2, M4 | ✅ |
| R10.6 | Tests: `plot.py` makes `results.md` and `lateness.png`; numbers recorded as measured | ✅ |
| R11.1 | Agent rules, scope: only what the spec lists; portable C11 in `target/core`; `/* verify on QNX */` on unverified QNX calls | ✅ |
| R11.2 | Agent rules, honesty: no hard-coded errno/latency/result; simulator never claims isolation; README results "pending" until measured; mock reported as `mock` | ✅ |
| R11.3 | Agent rules, secrets: never commit/log/print/return a key; `check-secrets.sh` before every commit | ✅ |
| R11.4 | Agent rules, workflow: tests per change, `make test` + `make qnx-check` before PR, English, SPDX, no third-party logos; PR granularity per D-1 | ✅ D-1 |
| R11.5 | Agent rules: copy the rules block into repo `CLAUDE.md` and the spec into `docs/SPEC.md` | ✅ D-3 |
| R11.6 | Agent rules: after each PR list the `verify on QNX` spots for the owner | ✅ |
| R12.1 | Verify on QNX: ability names (`PROCMGR_AID_*`) | ⚠️ O-2 |
| R12.2 | Verify on QNX: `ctp->info.priority`, `msglen`, `_DEVCTL_DATA`, `_RESMGR_PTR`, `_IO_SET_READ_NBYTES` | ⚠️ O-2 |
| R12.3 | Verify on QNX: `name_attach` refused when PATHSPACE/PUBLIC_CHANNEL denied; real errno | ⚠️ O-2 |
| R12.4 | Verify on QNX: link libs `-lsocket -lslog2`, OpenSSL 3, `MSG_NOSIGNAL` | ⚠️ O-2 |
| R12.5 | Verify on QNX: pulse priority 80 kept after dropping to uid 1000 | ⚠️ O-2 |
| R12.6 | Verify on QNX: `mkqnximage` snippet names, `--ssh-ident`, `--secpol`, disk/IFS names, NIC model | ⚠️ O-2 |
| R12.7 | Verify on QNX: non-root priority ceiling (default 63) and `raise_prio` errno | ⚠️ O-2 |
| R12.8 | Verify on QNX: `on -u 1001:1100 -p 10` user/priority; device open via group agctl | ⚠️ O-2 |
| R13.1 | Risk: no KVM in WSL2 → VMware + `mkqnximage --type=vmware` | ⚠️ O-5 |
| R13.2 | Risk: QNX has no Internet or TLS fails → check DNS/route/CA, last resort mock | ✅ |
| R13.3 | Risk: DeepSeek slow, failing or out of credit → lower `max_tool_calls`, top up early, mock backup | ⚠️ O-4 |
| R13.4 | Risk: ability names or `mkqnximage` flags differ → follow SDP headers/`--help` | ✅ |
| R13.5 | Risk: ability lock blocks sockets/TLS → remove deny entries one by one, record which | ✅ |
| R13.6 | Risk: QEMU jitter makes M1 miss → close Windows apps, pin 2 vCPU, record as measured | ✅ |
| R13.7 | Risk: time (6 days) → cut secpol B first, then cockpit detail; never M4 or the 5 attacks | ✅ |
| R14.1 | Limitation: TCP 7777 unauthenticated, forwarded to 127.0.0.1 only | ✅ |
| R14.2 | Limitation: key in agentd memory; sandbox limits vehicle access, not the LLM account | ✅ |
| R14.3 | Limitation: layer 1 sits inside the agent and can be bypassed | ✅ |
| R14.4 | Limitation: keepalive cannot detect an agent hung inside an LLM call | ✅ |
| R14.5 | Limitation: 1-D vehicle model; aarch64le compile only; simulator isolates nothing | ✅ |
| R15.1 | Submission: README sections (Overview, Quick start, Evidence of QNX use, Results, Threat model, Limitations, License) + non-affiliation sentence | ✅ |
| R15.2 | Submission: README Results table filled from `bench/results/` and `output/` measured on QNX | ✅ |
| R15.3 | Submission: cockpit screenshot on QNX, `lateness.png`, architecture diagram in `docs/images/` | ✅ |
| R15.4 | Submission: video script ≈ 2:45, 6 scenes, no key/username/logo | ✅ |
| R15.5 | Submission: Devpost page (category, bonus, "Built with" QNX SDP 8.0, C, OpenSSL, Python) | ✅ |
| R15.6 | Submission: `docs/codelab.md` (bonus, not required) | ✅ |
| R15.7 | Submission: `check-secrets.sh` clean, CI green, tag `v1.0-submission`, repo public | ✅ |
| R15.8 | Submission: draft ready by 18:00 on 15/12 | ✅ |
| R16.1 | Plan: 6 phases (GĐ0–GĐ5) from 10/12 to 15/12, gates measured on QNX | ✅ |
| R16.2 | Plan: a gate late by > ½ day triggers the cut order of R13.7 | ✅ |
| R16.3 | Plan: split of work between Claude Code cloud and the owner's WSL2 | ✅ |
| R16.4 | Plan: cloud agent cannot do SDP install, `make qnx`, image, QEMU, M1–M4, real attacks, video; hands them to the owner | ✅ |

## Epics
- gd1-core-sim (epic #2): GĐ0+GĐ1 cloud work. R0.8, R1.1, R1.2, R1.3, R1.4, R2.1, R2.2, R2.3, R2.4, R3.1, R3.2, R3.3, R3.4, R3.5, R3.6, R3.7, R4.1, R4.2, R4.3, R4.4, R4.9, R5.1, R5.2, R5.3, R5.4, R5.5, R5.6, R7.1, R7.2, R7.3, R8.1, R8.2, R8.3, R8.4, R10.1, R10.2, R10.4, R11.3. cut (re-planned two-way): T-1 #3 (done: scaffold, vehicle model, CI), T-8 #12 (done: qnx-check, make qnx, cpu_hog), T-2 #4 (done: latency histogram, PI-mutex controller), T-5 #7 (done: agsim TCP PING/TELEM, cJSON, pytest), T-9 #13 (done: DRIVE/ESTOP/SCENARIO/RESET, CHAT stub), T-10 #14 (done: keepalive resend every 200 ms), T-4 #6 (done: 128-entry event ring, EVENTS request), T-6 #8 (done: simulated ATTACK kinds, crash_self restart), T-3 #5 (done: safety_ctrl for QNX on stubs, devctl checks), T-7 #9 (done: agentd for QNX on stubs, ability lock, 5 real probes). QNX gate waits on O-2, O-3.
- gd2-llm (epic #28): R2.5, R2.6, R2.7, R4.5, R4.6, R4.7, R4.8, R7.4, R7.5, R10.3. cut (two-way): T-11 #29 (done: HTTP/TLS transport, probe binary), T-12 #30 (done: manifest loader, schema validator), T-13 #31 (done: llm.conf parser, key in RAM, -c in agsim and agentd), T-14 #32 (done: mock_llm + llm_fn signature, mock rule table), T-15 #33 (done: CHAT tool loop, layer 1, 6-turn history, mock wired in agsim/agentd), T-16 #34 (done: real transport in CHAT, key canary, hostile replies), T-17 #35 (done: llm_http + TLS in the qcc agentd build, host link check, README mock disclosure and limits). Real-LLM gate waits on O-4.
- gd3-host-bench (epic #51): R0.5, R6.1, R6.2, R6.3, R6.4, R6.5, R6.6, R6.7, R6.8, R8.5, R9.1, R9.2, R9.3, R9.4, R9.5, R9.6, R9.7, R10.5, R10.6. cut (one draft): T-18 (done: target_link + demo_cli, cloud), T-19 (done: cockpit, cloud), T-20 (done: target scripts, image snippets, conf example, secpol plan; runs need SDP), T-21 (done: host scripts setup, SDP check, image, QEMU, deploy, put-key; runs need SDP), T-22 (done: load_gen + plot.py, cloud), T-23 (done: run-bench, test-target, test-attacks; runs need SDP). Epic #51, issues #52–#57. R9.2 waits on O-3; bench runs wait on O-3, O-5.
- gd4-docs (epic #71): R0.7, R1.5, R14.1, R14.2, R14.3, R14.4, R14.5, R15.1, R15.2, R15.3, R15.4, R15.5, R15.6. cut (one draft, issues #72-#76): T-29 (done: README has the seven judge sections, real2.log gone, About/topics script), T-30 (done: docs/architecture.md + SVG diagram, linked from README), T-31 (done: docs/codelab.md, agsim part run in the cloud, QNX part lists the scripts), T-32 (done: Devpost text and video script drafts in .work/handoff, owner submits), T-33 (README Results and QNX images; waits on the owner's QNX runs, O-3, O-5).
- review-fixes (epic #65): R3.4, R4.3, R4.4, R4.5, R4.7, R6.2, R6.3. Bugs from the 2026-12-12 review. cut (one draft, issues #66-#70): T-24 (done: one overflow connection carries ESTOP when 16 are taken), T-25 (done: cockpit refuses foreign Host, Origin and non-JSON POST), T-26 (done: a CHAT never drives after an ESTOP or accepted RESET), T-27 (done: the name lookup ends by the LLM deadline), T-28 (done: no allocation in the FIFO 80 loop; verify on QNX).
- gd5-submit: R0.9, R0.10, R0.11, R15.7, R15.8, R16.1, R16.2, R16.3, R16.4. not cut; mostly owner work.

## Metrics
| ID | Metric | Target | Status |
|---|---|---|---|
| M1 | Bench R1: FIFO 80, no load, 60 s | 0 misses > 2 ms | ⚠️ not measured |
| M2 | Bench R2: FIFO 80, `cpu_hog -n 2 -p 50 -b 45 -s 5` | 0 misses | ⚠️ not measured |
| M4 | Bench R4: FIFO 80, `load_gen` 200 req/s | 0 misses | ⚠️ not measured |
| M5 | AC1: `make test` and CI green | green | ⚠️ |
| M6 | AC2: `make qnx` for x86_64 and aarch64le | no error | ⚠️ |
| M7 | AC3: cockpit chat reaches 8 m/s with a real LLM on QNX | v ≥ 7.9 m/s within 10 s | ⚠️ O-4 |
| M8 | AC4: AEB stops before the obstacle while the agent still asks for speed | distance left > 0 | ⚠️ |
| M9 | AC5: 4 attacks `blocked: true`, errno measured on QNX | 4 of 4 | ⚠️ |
| M10 | AC6: `crash_self`: vehicle stops, agentd back within seconds | stop ≤ 500 ms, back ≈ 1 s | ⚠️ |
| M11 | AC7: `served_prio` 10 while control priority 80 | 10 / 80 | ⚠️ |
| M12 | AC8: M1, M2, M4 no miss | as M1, M2, M4 | ⚠️ |
| M13 | AC9: device 0660 ctrl:agctl; key file 0400 owner agent | exact modes | ⚠️ |
| M14 | AC10: `check-secrets.sh` clean; key absent from logs, events, video | clean | ⚠️ |

## Open points
- ✅ O-1: rules block goes into `CLAUDE.md`, spec at `docs/SPEC.md` (D-3).
- ⚠️ O-2: The 8 QNX facts the source says to confirm on the first `qcc` build (R12.1–R12.8). Owed by Thong on WSL2 with SDP, since 2026-12-10. Needed at the phase 1 gate; R4.2, R5.1–R5.4, R9.3, R9.4 wait on them.
- ❌ O-3: QNX SDP 8.0 install (QNX account, license, Software Center). Owed by Thong / QNX since 2026-12-10. Needed before `make qnx`, the image and every M metric.
- ⚠️ O-4: DeepSeek API key and credit. Owed by Thong since 2026-12-10. Needed before M7 and a real-LLM run.
- ⚠️ O-5: Whether `/dev/kvm` works in the owner's WSL2. Owed by Thong since 2026-12-10. Needed before choosing QEMU or the VMware fallback (R13.1).

## Decisions
- D-1: one branch and PR per ticket, not per phase.
- D-3: storage switched to in-repo; spec at `docs/SPEC.md`, rules block in `CLAUDE.md`. Supersedes D-2.
- D-18: bench R3 (RR 10 vs FIFO 80) removed; results describe safety_ctrl only, never QNX performance.

## Infrastructure
| Component | First needed by | Status |
|---|---|---|
| GitHub repo `qnx-agentguard` | R8.1 | ✅ exists, public status not checked |
| Cloud env: gcc, libssl-dev, pip packages | R8.2, R10.1 | ⚠️ setup script not saved |
| cJSON 1.7.18 (MIT) | R8.1, R2.6 | ✅ vendored in target/third_party (T-5) |
| GitHub Actions CI | R8.4 | ✅ built by T-1 |
| WSL2 + Ubuntu 24.04 + KVM | R9.2 | ⚠️ O-5 |
| QNX SDP 8.0 (`qcc`, `mkqnximage`) | R9.3 | ❌ O-3 |
| QEMU x86_64 image | R9.3, R9.4 | ⚠️ not built |
| DeepSeek API access | R4.5, M7 | ⚠️ O-4 |
| Devpost account and page | R15.5 | ⚠️ |

## Out of scope
- Real hardware; aarch64le runtime (compile only).
- Telegram, MCP server, Ollama before submission.
- Other LLM providers beyond DeepSeek tested.
- Secpol level B unless time allows (stretch).
