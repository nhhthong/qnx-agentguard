# T-12: Capability manifest loader and schema validator

**Type:** feature
**Parent:** gd2-llm
**Requirements:** R2.6
**Blocked by:** None (can start immediately)
**Status:** in-progress
**Tracker:** #30
**New infrastructure:** none
**Files:** target/core/manifest.{h,c}, config/manifest.json, target/tests/test_core.c
**Proof:** `make test`: the shipped manifest loads 4 tools; a duplicate name and an unknown action are rejected; `set_cruise` speed 15 passes, 16 and an extra property are rejected; `emergency_stop` reason is checked by the ERE
**Step:** done
**Base:** main f9df000
**Baseline:** `make test`: 432 checks, 0 failures; pytest 19 passed

**What to build:** Load `manifest.json` (4 tools: `get_telemetry`, `set_cruise`, `emergency_stop`, `disable_safety_systems`) and validate tool arguments against the schema subset (`type`, `properties`, `required`, `additionalProperties:false`, `minimum`/`maximum`, `maxLength`, `enum`, `pattern` as POSIX ERE).

- [ ] Duplicate tool names and unknown actions reject the whole manifest
- [ ] Every schema keyword in the subset is checked, with a test per keyword
- [ ] `regcomp` use is tagged `/* verify on QNX */`

## Test plan (added by /dev:implement-ticket)
Tier: full. Four functions in `target/tests/test_core.c`, run by `make test`:
- `test_manifest_load`: shipped file loads 4 tools with the right actions; missing file, bad JSON, empty list fail.
- `test_manifest_reject`: duplicate name, unknown/missing action, missing name, unsupported keyword/type, bad ERE, `additionalProperties:true`, unknown `required` all reject the whole manifest.
- `test_manifest_validate`: `set_cruise` speed 15 ok, 16 / -0.1 rejected, steer bounds, required, type, extra property; `emergency_stop` ERE and length.
- `test_manifest_keywords`: `enum`, `integer`, `maxLength` on an inline manifest.

## Result
Done on branch `feature/30_manifest-loader`. Added `target/core/manifest.{h,c}` and `config/manifest.json` (4 tools), 4 tests, one Makefile line (`CORE_SRC += target/core/manifest.c`). `make test`: 481 checks, 0 failures. Every `regcomp`/`regexec` call is tagged `/* verify on QNX */`.
ASK: what is `path` in a tool entry? -> optional string (backend path, may be empty); not validated further.
ASK: `parameters` absent or `additionalProperties` absent? -> absent `parameters` means no arguments; extra properties are always rejected, `additionalProperties:true` rejects the manifest.

Review (/review-code, after merge; Standards, Spec, Adversary sonnet):
- Fixed: property, required and manifest keys were matched case-insensitively (`{"REASON":"x"}` passed `emergency_stop`; a manifest with `Speed` and `speed` applied the wrong schema): now case-sensitive; trailing garbage after the JSON document and a NUL in the file are refused; `manifest_find(m, NULL)` returns NULL; the file buffer is heap, not static (reentrant).
- Noted: 16-tool and 64 KiB caps are not in the spec; load-time consistency checks (a `minimum` on a string, a negative `maxLength`) are not all tested; maxLength counts bytes.
