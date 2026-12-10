# T-8: QNX stub headers, make qnx-check and make qnx, with cpu_hog

**Type:** feature
**Parent:** gd1-core-sim
**Requirements:** R1.2, R8.2, R8.4, R10.4
**Blocked by:** None (can start immediately)
**Status:** ready
**Tracker:** #12
**New infrastructure:** QNX stub headers in `target/tests/qnx_stubs/`, Makefile `qnx-check` and `qnx ARCH=` targets
**Files:** target/tests/qnx_stubs/, target/qnx/cpu_hog.c, Makefile, .github/workflows/ci.yml
**Proof:** `make qnx-check` exits 0 on cpu_hog.c and runs in CI; a deliberately misspelled QNX call in a scratch copy fails it; `make -n qnx ARCH=x86_64` prints the qcc commands
**Step:**
**Base:**
**Baseline:**

**What to build:** QNX-only code can be syntax-checked on Linux before anyone has qcc: minimal stub headers declare only what the code calls, `make qnx-check` runs `gcc -fsyntax-only -D__QNX__` over `target/qnx/*.c`, and `make qnx ARCH=x86_64|aarch64le` is ready for the owner. `cpu_hog` (FIFO 50 busy threads with `-n -p -b -s`) is the first file it checks.

- [ ] Stubs declare only what is called; every QNX call in the code carries `/* verify on QNX */`
- [ ] `make qnx-check` globs `target/qnx/*.c`, so later tickets extend it without Makefile edits
- [ ] `make qnx` uses `qcc -Vgcc_nto$(ARCH)`, outputs `build/qnx-$(ARCH)/`; not runnable here
- [ ] cpu_hog options per the bench matrix (`-n 2 -p 50 -b 45 -s 5`)

## Test plan (added by /dev:implement-ticket)

## Result
