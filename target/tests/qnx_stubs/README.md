# QNX stub headers

Declarations only, for `make qnx-check` (`gcc -fsyntax-only -D__QNX__`) on Linux, where QNX SDP is not installed.

- Declare only what `target/qnx/*.c` calls; no bodies, nothing is linked.
- Shape follows the QNX SDP 8.0 documentation; the real headers win. Each QNX-specific call site carries `/* verify on QNX */` until a qcc build confirms it.
- POSIX headers (pthread, sched, time, signal, sockets) come from the host system, not from here.

No stubs yet: `cpu_hog.c` uses POSIX only. The first headers arrive with `safety_ctrl.c` (T-3).
