# T-29: README ready for judges: threat model, evidence section, no stray files

**Type:** task
**Parent:** gd4-docs
**Requirements:** R0.7, R1.5, R14.1, R14.2, R14.3, R14.4, R14.5, R15.1
**Blocked by:** None (can start immediately)
**Status:** done
**Tracker:** #72
**New infrastructure:** none
**Files:** README.md, real2.log, .work/handoff/repo-about.sh
**Proof:** `grep -E '^## ' README.md` lists Overview, Quick start, Evidence of QNX use, Results, Threat model, Limitations, License in that order; `grep -c 'come later' README.md` prints 0; `git ls-files real2.log` prints nothing; `scripts/check-secrets.sh` prints `check-secrets: clean`
**Step:** close
**Base:** a3f5b3e
**Baseline:** green: `make test` -> 1069 checks, 0 failures; 229 passed, 1 skipped

**What to build:** A judge who opens the repo sees, in English, what the project claims and where the proof is. README gets the seven sections the SPEC checklist names: Overview (the "LLM proposes, QNX decides" claim and the non-affiliation sentence), Quick start (agsim first, then QNX), Evidence of QNX use (each QNX mechanism with the file that uses it and the script that shows it), Results (stays "pending" until T-32), Threat model (risk -> what stops it -> QNX mechanism, from the SPEC summary table), Limitations (the five R14 lines, already present), License. The "Full docs ... come later" line goes. The stray `real2.log` (a bash error log) leaves the repo. `.work/handoff/repo-about.sh` holds the `gh repo edit` command for the About text and topics, for the owner to run.

- [x] Seven sections present, in the SPEC order, all in English
- [x] Threat model table matches the SPEC summary table and names no third-party brand
- [x] Evidence section points only at files and scripts that exist; no number that was not measured on QNX
- [x] "come later" line removed; `real2.log` removed from git
- [x] `repo-about.sh` sets the description and topics with `gh repo edit`; it is not run by the agent
- [x] `scripts/check-secrets.sh` clean; CI green

## Test plan (added by /dev:implement-ticket)

Tier: docs (Standards + Spec review only)
Seams: the README text, the files and scripts it names, docs/SPEC.md summary table and checklist
Baseline: `make test` at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| Seven sections in SPEC order | grep | `grep -E '^## ' README.md` | SPEC checklist |
| "come later" gone, real2.log untracked | grep | `grep -c 'come later' README.md` -> 0; `git ls-files real2.log` -> empty | ticket |
| Every named file and script exists and does what the README says | review | Standards + Spec reviewer opened each one | ticket criterion 3 |
| No secrets | script | `scripts/check-secrets.sh` | ticket criterion 6 |

Not applicable:
- unit tests: no code changed

## Result

Goal: a judge sees in English what the project claims and where the proof is.

What changed:
- `README.md`: seven sections in SPEC order (Overview, Quick start, Evidence of QNX use, Results, Threat model, Limitations, License). Overview keeps the claim and the non-affiliation sentence; Quick start runs agsim and the cockpit first, then the QNX build, image and deploy; Mock LLM became a subsection. Evidence: one row per QNX mechanism with the file that uses it and the script that shows it. Threat model: the SPEC summary table in English plus the five layers. Results unchanged ("pending" until the QNX runs, T-33). Limitations unchanged.
- `real2.log` (a bash error log) removed from git.
- `.work/handoff/repo-about.sh`: `gh repo edit` with the About text and topics, for the owner to run (not run here).

Proof (run in this session):
- `grep -E '^## ' README.md` -> the seven sections in order; `grep -c 'come later' README.md` -> 0; `git ls-files real2.log` -> empty; `scripts/check-secrets.sh` -> `check-secrets: clean`.
- Verdict: VERIFIED (CI on the PR)

Review (`dev:review-code`, Standards and Spec): Act on: the procmgr row listed six abilities for both processes, while agentd locks ten and safety_ctrl only SPAWN and FORK -> row now says which process loses what; "the scripts refuse a non-QNX target" was true only of test-target.sh and test-attacks.sh -> sentence names them and says run-bench.sh uses ssh. Consider (taken): no setup step before the cockpit -> `scripts/setup-host.sh` first and `.venv/bin/python`; users and group come from `image/local/snippets/` -> added; `make qnx-check` runs without QNX -> moved to the Linux block. Dismissed: "BlackBerry QNX" in the required non-affiliation sentence; "Only DeepSeek has been tested" (already there, matches the SPEC).

Verify on QNX: none. Owner: run `.work/handoff/repo-about.sh` once to set the About text and topics.

Applied: implement-ticket, test-plan, review-code (Standards, Spec)
skip: Impact, Adversary: docs only, no code
