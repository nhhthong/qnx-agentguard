# Workflow

The settings skills read before they commit, open a PR or record a note. What each setting means is in the skills; this file holds only this repo's values. Where the repo already states a rule (CONTRIBUTING, a PR template), that rule wins: name its source here.

- **Mode**: `empowerment`. Only a person changes this line.
- **Storage**: `in-repo`
- **Delivery**: `pr`
- **Commit messages**: Conventional Commits, in English (source: docs/SPEC.md, "Quy tắc cho agent triển khai")
- **Always pause**: deleting data, a migration on a shared database, a force-push, a deploy, a merge into the default or production branch, a message to a customer; committing, logging or sending an API key; submitting to Devpost.
- **Models**: `explore: sonnet; review: sonnet; adversary: opus, sonnet; design: opus, sonnet; implement: inherit`

Delivery `pr`:

- **Branch names**: `feature/{ticket-id}_{slug}`: `ticket-id` is the GitHub issue number, `slug` a short lowercase-hyphenated English summary of the ticket, for example `feature/12_vehicle-core`. One branch and one PR per ticket (D-1)
- **PR size cap**: none
- **PR template**: none in the repo; follow `review-pr`
- **Reviewers**: owner (`nhhthong`)
- **Other rules**: `make test` and `make qnx-check` pass and `scripts/check-secrets.sh` is clean before a PR (once they exist)

## Delivery loop (retro 2026-12-11, D-16)

One PR per ticket carries everything: code, review fixes, and the ticket file set to `done` with its spec-index line. No separate "chore" PR for status or notes; a note found after merge rides with the next ticket's PR.

1. **Safety checklist first.** The implement prompt includes this list, so the Adversary finds new faults only:
   - an API key never reaches a reply, event, log or error, including echoed arguments and names;
   - input from the LLM or network: NUL bytes (`\u0000`), trailing bytes after JSON, oversized or deeply nested values, clipping on UTF-8 boundaries;
   - state captured before a wait (ESTOP, RESET, restart) is checked again after it; no action runs from a stale request;
   - nothing can queue without a bound; the operator path (ESTOP) keeps a connection slot and never waits on CHAT;
   - every wait has a deadline; every new lock has a stated order; no nested call on a held non-recursive mutex.
2. **Review tier by risk.** Full five axes (Standards, Spec, Impact, Adversary x2) when the ticket touches safety, secrets, network or locking (T-16). Standards + Spec only for wiring, docs or tests (T-17).
3. **Review fixes in the same PR**, and a regression test per Act-on finding. Run the new test against the old code once and note whether it was red.
4. **Progress line**, the last line of every turn: `ticket . step . PR . CI . waiting on you`. Source: `node .claude/skills/session-progress/state.mts`.
5. **Hard timeouts.** The Makefile test targets carry `timeout 100`; a hung test fails there. Anything longer goes in the background. Kill a hung run by pid and report it.

What each recurring mistake is enforced by: the rule table in `CLAUDE.md`.

## What Mode decides

| | `micromanagement` | `empowerment` |
|---|---|---|
| A skill says ask or wait | Ask and wait | Take the recommended answer, write `ASK: <question> -> <answer>` in the ticket's `## Result` (a `note` line when there is no ticket) |
| Git writes (`git commit`, non-force `git push`) | Printed for you to run | Run by the agent |
| Tracker and pull request writes (`gh`, `glab`) | Printed; reading is always fine | Run by the agent |
| Review | Named for you: `/dev:review-code <ID>` | Run by the agent before delivery |
| Entry-point skills (`plan-*`, `implement-*`, `review-code`, `review-learn`) | You type them | The agent starts them when the work reaches them |
| Ticket `done` | When you confirm the commit or merge | In the commit that delivers it (with `pr`: once merged) |

Both modes stop at `Always pause`. A direct request in a session ("commit it") is honoured in both. No `Mode` line means `micromanagement`. Under `empowerment` a choice that is hard to reverse (a data store, a public API shape, a service boundary, an auth model, how money is handled) is still made, with its rejected options recorded so a person can reverse it.

`Models` is the Agent tool's `model` value per kind of subagent; a list means spread the subagents across those models; a missing entry means `inherit`.

## Notes

`.work/notes.md`, one line per entry, appended, never edited:

```
<ID> | YYYY-MM-DD | <kind> | <tags> | <text>
```

- **ID**: `D-n` decision, `I-n` issue, `A-n` attempt, `F-n` fix, `N-n` note; the next number is the highest with that prefix plus one.
- **tags**: the ticket or epic (`T-4`, `epic:login`), requirement codes, and for a note one of `gotcha`, `lesson`, `structure`, `convention`, `glossary`.
- **text**: decision `<title>: <reason>. Rejected: <options>.` (a replacement starts `supersedes D-n:`); issue `<error message> :: <symptom>`; attempt `for I-n: <tried> -> failed|partial|worked`; fix `for I-n: <change> (unconfirmed|confirmed)`.
- To change an entry, append a line with the same ID: the last line with an ID is its current state.
- Search with `grep -i <words> .work/notes.md`; mask secrets before writing.
