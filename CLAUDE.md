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

---

**These guidelines are working if:** fewer unnecessary changes in diffs, fewer rewrites due to overcomplication, and clarifying questions come before implementation rather than after mistakes.
