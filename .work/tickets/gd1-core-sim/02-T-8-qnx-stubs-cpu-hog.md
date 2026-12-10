# T-8: QNX stub headers, make qnx-check and make qnx, with cpu_hog

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R1.2, R8.2, R8.4, R10.4
**Blocked by:** None (can start immediately)
**Status:** in-review
**Tracker:** #12
**New infrastructure:** QNX stub headers in `target/tests/qnx_stubs/`, Makefile `qnx-check` and `qnx ARCH=` targets
**Files:** target/tests/qnx_stubs/, target/qnx/cpu_hog.c, Makefile, .github/workflows/ci.yml
**Proof:** `make qnx-check` exits 0 on cpu_hog.c and runs in CI; a deliberately misspelled QNX call in a scratch copy fails it; `make -n qnx ARCH=x86_64` prints the qcc commands
**Step:** deliver
**Base:** d914930
**Baseline:** green (`make test`: 48 checks, 0 failures)

**What to build:** QNX-only code can be syntax-checked on Linux before anyone has qcc: minimal stub headers declare only what the code calls, `make qnx-check` runs `gcc -fsyntax-only -D__QNX__` over `target/qnx/*.c`, and `make qnx ARCH=x86_64|aarch64le` is ready for the owner. `cpu_hog` (FIFO 50 busy threads with `-n -p -b -s`) is the first file it checks.

- [x] Stubs declare only what is called; every QNX call in the code carries `/* verify on QNX */`
- [x] `make qnx-check` globs `target/qnx/*.c`, so later tickets extend it without Makefile edits
- [x] `make qnx` uses `qcc -Vgcc_nto$(ARCH)`, outputs `build/qnx-$(ARCH)/`; not runnable here
- [x] cpu_hog options per the bench matrix (`-n 2 -p 50 -b 45 -s 5`)

## Test plan (added by /dev:implement-ticket)

Tier: light (Seen: a broken stub or Makefile rule fails the build at once; Undone by revert: yes; Contained: yes, new targets and a new file, no callers: `grep -rn "qnx" Makefile .github` empty at Base)
Seams:
- `make qnx-check` (exit code)
- `make -n qnx ARCH=x86_64` (printed commands)
- `cpu_hog -n -p -b -s` (CLI)
Baseline: `make test` green at Base

| What | Kind | Proof | Expected value comes from |
|---|---|---|---|
| QNX files syntax-check on Linux; an undeclared or misspelled call fails | smoke | `make qnx-check` exits 0; a scratch copy with a misspelled call exits non-zero | SPEC "Makefile" row `qnx-check` |
| qcc build commands per arch | smoke | `make -n qnx ARCH=x86_64` and `ARCH=aarch64le` print `qcc -Vgcc_ntox86_64` / `-Vgcc_ntoaarch64le` into `build/qnx-$(ARCH)/` | SPEC "Makefile" row `qnx` |
| cpu_hog runs N FIFO threads at prio P, busy B ms / sleep S ms | smoke (by hand, as root here) | `timeout 2 build/host/cpu_hog_linux -n 2 -p 50 -b 45 -s 5` prints each thread's policy FIFO and priority 50 | SPEC R2 row `cpu_hog -n 2 -p 50 -b 45 -s 5` |

Not applicable:
- unit tests: no logic beyond argument parsing and a busy loop; the smoke runs cover it

## Result

Goal: QNX code syntax-checks on Linux and the bench load tool exists. Added `make qnx-check` (gcc `-fsyntax-only -D__QNX__ -Werror=implicit-function-declaration` over `target/qnx/*.c`, stubs first on the include path), `make qnx ARCH=` (qcc, `build/qnx-$(ARCH)/`), CI step, `target/qnx/cpu_hog.c`, `target/tests/qnx_stubs/README.md`.

Proof: `make qnx-check` exits 0; a scratch copy with `pthread_creat` fails (`error: implicit declaration of function 'pthread_creat'`); `make -n qnx ARCH=x86_64` prints `qcc -Vgcc_ntox86_64 ... -o build/qnx-x86_64/cpu_hog`, same for aarch64le; `timeout 2 cpu_hog -n 2 -p 50 -b 45 -s 5` (Linux build, root) prints `thread 0 policy=FIFO prio=50` and `thread 1 policy=FIFO prio=50`; `-n 0` exits 2. `make test` still `48 checks, 0 failures`. Verdict: VERIFIED (Linux); qcc build NOT VERIFIED (no SDP here).

Decisions:
- ASK: add stub headers now although cpu_hog calls no QNX API? -> no: stubs declare only what is called; first headers come with T-3.
- ASK: cpu_hog runs until killed (spec gives no duration flag)? -> yes; bench.sh stops it.
Review (`/review-code`, Standards + Spec on sonnet; Impact and Adversary skipped: tier light, nothing existing reads the change): fixed `verify on QNX` markers on the FIFO priority range and `pthread_attr_setschedpolicy`; README reworded. Noted: stub dir empty until T-3; `make qnx` builds only cpu_hog until T-3/T-7. Dismissed: defaults repeated in the header comment (nit, values fixed by the spec).
verify on QNX: `target/qnx/cpu_hog.c` FIFO range and explicit FIFO scheduling; `make qnx` with qcc.
Applied: test-plan, review-code; skip: test-tdd: tier light smoke proofs only.
