# CLAUDE.md

Behavioral guidelines to reduce common LLM coding mistakes. Merge with project-specific instructions as needed.

**Tradeoff:** These guidelines bias toward caution over speed. For trivial tasks, use judgment.

## 1. Think Before Coding

**Don't assume. Don't hide confusion. Surface tradeoffs.**

Before implementing:
- State your assumptions explicitly. If uncertain, resolve it (see section 5) or ask.
- If multiple interpretations exist, present them - don't pick silently.
- If a simpler approach exists, say so. Push back when warranted.
- If something is unclear, stop. Name what's confusing. Investigate, then ask only what investigation can't answer.

## 2. Simplicity First

**Minimum code that solves the problem. Nothing speculative.**

- No features beyond what was asked.
- No abstractions for single-use code.
- No "flexibility" or "configurability" that wasn't requested.
- No error handling for impossible scenarios.
- If you write 200 lines and it could be 50, rewrite it.

Ask yourself: "Would a senior engineer say this is overcomplicated?" If yes, simplify.

## 3. Surgical Changes

**Touch only what you must. Clean up only your own mess.**

When editing existing code:
- Don't "improve" adjacent code, comments, or formatting.
- Don't refactor things that aren't broken.
- Match existing style, even if you'd do it differently.
- If you notice unrelated dead code, mention it - don't delete it.

When your changes create orphans:
- Remove imports/variables/functions that YOUR changes made unused.
- Don't remove pre-existing dead code unless asked.

The test: Every changed line should trace directly to the user's request.

## 4. Goal-Driven Execution

**Define success criteria. Loop until verified.**

Transform tasks into verifiable goals:
- "Add validation" → "Write tests for invalid inputs, then make them pass"
- "Fix the bug" → "Write a test that reproduces it, then make it pass"
- "Refactor X" → "Ensure tests pass before and after"

For multi-step tasks, state a brief plan:
```
1. [Step] → verify: [check]
2. [Step] → verify: [check]
3. [Step] → verify: [check]
```

Strong success criteria let you loop independently. Weak criteria ("make it work") require constant clarification.

## 5. Resolve Ambiguity Proactively

**When something is ambiguous, find the answer yourself. Evidence beats guessing; guessing beats waiting.**

When requirements, APIs, behavior, or design options are unclear:
- First look: read the code, docs, configs, tests, and `--help` output.
- If still unclear and cheap to test, build a small prototype, mock test, or smoke test to compare candidate approaches. Pick the option that best fits this project (correctness, simplicity, performance, fit with existing code).
- Keep experiments small and throwaway: put them in a scratch location (e.g. `/tmp` or an untracked `scratch/` dir), not in the main code. Delete them or don't commit them unless asked.
- Report briefly: options tried → what the evidence showed → option chosen and why.
- Ask the user only when evidence can't decide: product/business intent, irreversible or destructive actions, security tradeoffs, or cost/permission questions.
- Don't prototype what a doc lookup answers, and don't let experiments grow into the feature.

## 6. Skills

Standalone skills from [nhhthong/skills](https://github.com/nhhthong/skills) live in `.claude/skills/`. Invoke as `/<skill-name>` (e.g. `/setup-repo`, `/ask-me`). In skill text, `<skills folder>` means `.claude/skills`.

## Agent skills

### Issue tracker

GitHub Issues (`nhhthong/qnx-agentguard`), via `gh`. See `docs/agents/issue-tracker.md`.

### Domain docs

Single-context: `GLOSSARY.md` and `docs/adr/` at the repo root. See `docs/agents/domain.md`.

### Workflow

Mode `empowerment`, storage `in-repo`, delivery `pr` (branch `feature/{ticket-id}_{slug}`, one PR per ticket); notes in `.work/notes.md`, spec index in `.work/spec-index.md`. See `docs/agents/workflow.md`.

## 7. QNX AgentGuard rules

Spec: `docs/SPEC.md`. When the spec and the code disagree, follow the spec and say so in the PR.

**Scope**
- Build only what the spec lists. No MCP server, Telegram, Ollama or ARM hardware before submission.
- Keep `target/core` portable C11: no QNX headers there. QNX-only code lives in `target/qnx/`.
- Every QNX API call you could not compile with qcc gets a `/* verify on QNX */` comment.

**Evidence and honesty**
- Never hard-code an errno, a latency or a test result. Attack replies carry the errno measured at run time.
- The simulator never claims isolation: its attacks return `"simulated": true` and error `"SIMULATED"`.
- README result tables stay "pending" until filled from `bench/results/` or `output/` produced on QNX.
- The mock LLM is always reported as model `mock`.

**Secrets**
- Never commit, log, print or return over TCP an API key. Keys live in `*.key` or `secrets/` (git-ignored).
- Run `scripts/check-secrets.sh` before every commit.

**Workflow**
- One branch and PR per ticket (`feature/{ticket-id}_{slug}`). `make test` and `make qnx-check` must pass before a PR.
- New behaviour needs a test: C core -> `target/tests/test_core.c`, protocol/host -> `host/tests/`.
- Foreground commands must finish in under 2 minutes; long runs go in the background.
- English for code, comments, README and commit messages. MIT header (SPDX) in every source file.
- Do not add third-party logos or trademarks to the UI, docs or video assets.
- After each PR, list the `verify on QNX` spots for the owner.

## 8. Rule table (what enforces each rule)

A rule that repeats while it says `written only` moves up one level at the next retro.

| Mistake (times seen) | Enforced by |
|---|---|
| QNX call without `/* verify on QNX */` (3) | `check: scripts/check-verify-tags.sh` (in `make qnx-check`, CI) |
| Data race, stale state after a wait (4) | `test: make test-tsan` (CI) |
| Hung or over-long test (2) | `check: timeout 100` in the Makefile test targets |
| Ticket files break the ticket rules (2) | `check: node .claude/skills/plan-tickets/check-tickets.mts .work/tickets` (CI) |
| Key committed | `check: scripts/check-secrets.sh` (CI) |
| Key echoed in a reply, event or error (2) | `test: assert_no_secret` in `host/tests/conftest.py` (test_tls.py) |
| Hostile input passes a parser (3) | `test: test_tls.py::test_hostile_*` (LLM replies) |
| Regression test not seen red first (2) | written only |


---

**These guidelines are working if:** fewer unnecessary changes in diffs, fewer rewrites due to overcomplication, and clarifying questions come before implementation rather than after mistakes.
