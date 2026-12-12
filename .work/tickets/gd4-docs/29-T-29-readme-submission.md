# T-29: README ready for judges: threat model, evidence section, no stray files

**Type:** task
**Parent:** gd4-docs
**Requirements:** R0.7, R1.5, R14.1, R14.2, R14.3, R14.4, R14.5, R15.1
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** none yet
**New infrastructure:** none
**Files:** README.md, real2.log, .work/handoff/repo-about.sh
**Proof:** `grep -E '^## ' README.md` lists Overview, Quick start, Evidence of QNX use, Results, Threat model, Limitations, License in that order; `grep -c 'come later' README.md` prints 0; `git ls-files real2.log` prints nothing; `scripts/check-secrets.sh` prints `check-secrets: clean`
**Step:**
**Base:**
**Baseline:**

**What to build:** A judge who opens the repo sees, in English, what the project claims and where the proof is. README gets the seven sections the SPEC checklist names: Overview (the "LLM proposes, QNX decides" claim and the non-affiliation sentence), Quick start (agsim first, then QNX), Evidence of QNX use (each QNX mechanism with the file that uses it and the script that shows it), Results (stays "pending" until T-32), Threat model (risk -> what stops it -> QNX mechanism, from the SPEC summary table), Limitations (the five R14 lines, already present), License. The "Full docs ... come later" line goes. The stray `real2.log` (a bash error log) leaves the repo. `.work/handoff/repo-about.sh` holds the `gh repo edit` command for the About text and topics, for the owner to run.

- [ ] Seven sections present, in the SPEC order, all in English
- [ ] Threat model table matches the SPEC summary table and names no third-party brand
- [ ] Evidence section points only at files and scripts that exist; no number that was not measured on QNX
- [ ] "come later" line removed; `real2.log` removed from git
- [ ] `repo-about.sh` sets the description and topics with `gh repo edit`; it is not run by the agent
- [ ] `scripts/check-secrets.sh` clean; CI green

## Test plan (added by /dev:implement-ticket)

## Result
