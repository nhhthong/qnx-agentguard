# T-31: Codelab: run AgentGuard on the simulator, then on QNX

**Type:** task
**Parent:** gd4-docs
**Requirements:** R15.6
**Blocked by:** T-30
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** docs/codelab.md, README.md
**Proof:** every command in the agsim part of `docs/codelab.md` runs on a fresh clone in the cloud and gives the output the page shows (the run log goes in the ticket's Result); the QNX part names only scripts that exist in `scripts/` and `image/target/`
**Step:**
**Base:**
**Baseline:**

**What to build:** A step-by-step lab for the Codelab bonus. Part 1 on any Linux box: build, start `agsim -m`, open the cockpit, drive by chat, see a tool `denied`, run a simulated attack and read why it says "simulated". Part 2 on QNX 8.0 in QEMU: build the image, deploy, put the key, run the 4 real attacks and `crash_self`, read the errno and the link gap. Each step says what to look for and which protection layer it shows. The mock LLM is named as the mock wherever it is used.

- [ ] Part 1 commands verified on agsim in this session
- [ ] Part 2 uses only existing scripts; steps that need the SDP are marked as such
- [ ] No key, user name or third-party logo in the page
- [ ] README links the codelab

## Test plan (added by /dev:implement-ticket)

## Result
