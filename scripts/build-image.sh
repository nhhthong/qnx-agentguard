#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# build-image.sh: builds the QEMU x86_64 QNX image (docs/SPEC.md, "Image và QEMU"). Copies
# image/local (the user and boot snippets) into output/image and runs mkqnximage there. Needs the
# SDP environment (scripts/install-sdp.sh). The binaries are not in the image: deploy.sh puts them
# on /data, so a redeploy needs no new image.
set -euo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/build-image.sh   (needs the QNX SDP environment and ~/.ssh/id_ed25519.pub)"
    exit 0
fi
cd "$(dirname "$0")/.."
if [ -z "${QNX_HOST:-}" ] && [ -f "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" ]; then
    # verify on QNX: the SDP's environment script puts mkqnximage on PATH
    set +u; source "${QNX_SDP:-$HOME/qnx800}/qnxsdp-env.sh" >/dev/null; set -u
fi
command -v mkqnximage >/dev/null || { echo "build-image.sh: mkqnximage not found; run scripts/install-sdp.sh" >&2; exit 1; }
[ -f "$HOME/.ssh/id_ed25519.pub" ] || { echo "build-image.sh: ~/.ssh/id_ed25519.pub missing; run scripts/setup-host.sh" >&2; exit 1; }
mkdir -p output/image
# verify on QNX: mkqnximage reads local/snippets/{passwd_file,group_file,post_start}.custom (R12.6)
cp -R image/local output/image/
cd output/image
# verify on QNX: --type, --arch, --hostname, --ssh-ident (root's authorized key), --secpol and --build
# as in mkqnximage --help (R12.6)
mkqnximage --type=qemu --arch=x86_64 --hostname=agentguard --ssh-ident="$HOME/.ssh/id_ed25519.pub" \
    --secpol=open --build
rm -f ../known_hosts   # a new image has a new SSH host key
echo "build-image.sh: image in output/image. Next: scripts/run-qemu-user.sh"
