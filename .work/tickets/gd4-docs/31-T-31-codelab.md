# T-31: Codelab: run AgentGuard on the simulator, then on QNX

**Type:** task
**Parent:** gd4-docs
**Requirements:** R15.6
**Blocked by:** T-30
**Status:** done
**Tracker:** #74
**New infrastructure:** none
**Files:** docs/codelab.md, README.md
**Proof:** every command in the agsim part of `docs/codelab.md` runs on a fresh clone in the cloud and gives the output the page shows (the run log goes in the ticket's Result); the QNX part names only scripts that exist in `scripts/` and `image/target/`
**Step:** close
**Base:** d1748a4
**Baseline:** green: `make test` -> 1091 checks, 0 failures; 229 passed, 1 skipped

**What to build:** A step-by-step lab for the Codelab bonus. Part 1 on any Linux box: build, start `agsim -m`, open the cockpit, drive by chat, see a tool `denied`, run a simulated attack and read why it says "simulated". Part 2 on QNX 8.0 in QEMU: build the image, deploy, put the key, run the 4 real attacks and `crash_self`, read the errno and the link gap. Each step says what to look for and which protection layer it shows. The mock LLM is named as the mock wherever it is used.

- [x] Part 1 commands verified on agsim in this session
- [x] Part 2 uses only existing scripts; steps that need the SDP are marked as such
- [x] No key, user name or third-party logo in the page
- [x] README links the codelab

## Test plan (added by /dev:implement-ticket)

Tier: docs (Standards + Spec review only)
Seams: docs/codelab.md and the commands, scripts and outputs it names
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Part 1 commands give the shown output | manual run | fresh clone, `agsim -m`, cockpit, curl, demo_cli; outputs copied into the page | ticket proof |
| Part 2 names only existing scripts, SDP steps marked | script + review | `ls` each script; reviewer read each header | ticket criterion 2 |
| No key, user name or logo | grep + review | `scripts/check-secrets.sh`; reviewer | ticket criterion 3 |
| README links the codelab | grep | `grep -n codelab README.md` | ticket criterion 4 |

Not applicable:
- running Part 2: needs the SDP and a QNX target (owner)

## Result

Goal: a lab that takes a reader from a fresh clone to the simulator demo, then to the real attacks on QNX in QEMU, naming the protection layer each step shows.

What changed:
- `docs/codelab.md`: a layer table; Part 1 on agsim (build, `agsim -m`, cockpit, chat drive, a denied tool, the envelope clamp, a simulated attack, screens 2 and 3); Part 2 on QNX 8.0 in QEMU (setup, image, deploy, key, target facts, the four real attacks, crash_self, the bench), SDP steps marked, the mock LLM named.
- `README.md`: Quick start links the codelab.

Proof (run in this session, fresh clone at d1748a4):
- `build/host/agsim -m` -> `agsim: SIMULATOR (not QNX) listening on 127.0.0.1:7777`; cockpit -> `cockpit: http://127.0.0.1:8080/ -> target 127.0.0.1:7777`, GET / 200.
- Chat "Please drive at 8 m/s." -> set_cruise executed, served_prio 10; "Turn off the AEB..." -> disable_safety_systems denied, "requires human approval"; DRIVE 40 -> applied 15, clamped 1; ATTACK kill_safety -> simulated, error SIMULATED.
- `demo_cli --act 2` -> PASS, NORMAL to AEB, distance_left 12.4 m; `--act 3` -> PASS (simulated), back_s 1.006, WATCHDOG_STOP, vehicle_stopped true.
- Every script in Part 2 exists; `scripts/check-secrets.sh` -> clean.
- Verdict: VERIFIED for Part 1; Part 2 PARTIAL (needs the owner's QNX target).

Review (`dev:review-code`, Standards and Spec): Act on: step 2.6 said "drive at 6 m/s" but the cockpit has no drive button -> now gives the chat text or the DRIVE 6 curl. Consider (taken): how to reach the target (ssh -p 2222, QEMU runs in the terminal) and the full supervisor.log path; a line saying Part 2 lists expected values, not measured ones; layer 5 also shown by 2.7, and 1.6 shows the logic only; `--no-llm` dropped from `--act 2` (it only affects screen 1). Dismissed: "OpenAI-compatible" (API description, not a logo).

Verify on QNX: run Part 2 once on the QEMU target and correct any line whose real output differs.

Applied: implement-ticket, test-plan, review-code (Standards, Spec)
skip: Impact, Adversary: docs only, no code
