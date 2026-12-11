#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# install-sdp.sh: checks the QNX SDP 8.0 install (docs/SPEC.md, "Windows 11 + WSL2" step 4).
# The SDP itself is installed with QNX Software Center (a QNX account and licence are needed);
# this script sources its environment and checks qcc for x86_64 and aarch64le and mkqnximage.
set -uo pipefail
SDP=${QNX_SDP:-$HOME/qnx800}
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/install-sdp.sh   (QNX_SDP=<dir>, default ~/qnx800)"
    echo "1. Install QNX Software Center, sign in, install 'QNX SDP 8.0' into $SDP."
    echo "2. Run this script: it checks qcc (x86_64, aarch64le) and mkqnximage."
    exit 0
fi
if [ -z "${QNX_HOST:-}" ]; then
    if [ ! -f "$SDP/qnxsdp-env.sh" ]; then
        echo "install-sdp.sh: $SDP/qnxsdp-env.sh not found; install the SDP first (see -h)" >&2
        exit 1
    fi
    # verify on QNX: the SDP's environment script name and that it sets QNX_HOST and QNX_TARGET
    # shellcheck disable=SC1091
    set +u; source "$SDP/qnxsdp-env.sh" >/dev/null; set -u
fi
bad=0
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
printf '#include <stdio.h>\nint main(void){puts("ok");return 0;}\n' >"$tmp/hello.c"
for arch in x86_64 aarch64le; do
    # verify on QNX: qcc -V names the targets gcc_ntox86_64 and gcc_ntoaarch64le
    if qcc -Vgcc_nto$arch -o "$tmp/hello-$arch" "$tmp/hello.c" 2>"$tmp/err-$arch"; then
        echo "install-sdp.sh: qcc $arch: ok"
    else
        echo "install-sdp.sh: qcc $arch: FAILED"; sed 's/^/  /' "$tmp/err-$arch"; bad=1
    fi
done
# verify on QNX: mkqnximage is on PATH after sourcing the SDP and accepts --help
if mkqnximage --help >/dev/null 2>&1; then
    echo "install-sdp.sh: mkqnximage: ok"
else
    echo "install-sdp.sh: mkqnximage: not found or failed"; bad=1
fi
[ "$bad" -eq 0 ] && { echo "install-sdp.sh: SDP ready. build-image.sh and deploy.sh source $SDP/qnxsdp-env.sh themselves;"
                   echo "  for make qnx by hand, run: source $SDP/qnxsdp-env.sh"; }
exit "$bad"
