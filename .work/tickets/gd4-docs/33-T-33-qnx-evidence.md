# T-33: README Results and evidence images from the owner's QNX runs

**Type:** task
**Parent:** gd4-docs
**Requirements:** R15.2, R15.3
**Blocked by:** T-29
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** README.md, docs/images/lateness.png, docs/images/cockpit-qnx.png, bench/results/
**Proof:** every number in the README Results tables appears in a file under `bench/results/` or `output/` produced on QNX (cite the file per row); `docs/images/lateness.png` is the output of `bench/plot.py` on those runs; `docs/images/cockpit-qnx.png` shows the header `QNX 8.0 target`
**Step:**
**Base:**
**Baseline:**

**What to build:** Turn the owner's QNX runs into the evidence the README promises. The owner runs `scripts/run-bench.sh` (M1, M2, M4), `scripts/test-attacks.sh` (4 attacks and `crash_self`) and takes a cockpit screenshot on QNX; this ticket copies the results in, fills the Results tables from them, makes `lateness.png` with `bench/plot.py`, and leaves "pending" on any cell with no measured source. It can start only once those runs exist, which needs the QNX SDP install (O-3) and the KVM check (O-5).

- [ ] Owner's run outputs are in `bench/results/` and `output/` (needs O-3, O-5)
- [ ] Results tables filled only from those files; any cell without a source stays "pending"
- [ ] `lateness.png` and the QNX cockpit screenshot in `docs/images/`, linked from README
- [ ] Screenshot holds no key, user name or third-party logo; `scripts/check-secrets.sh` clean

## Test plan (added by /dev:implement-ticket)

## Result
