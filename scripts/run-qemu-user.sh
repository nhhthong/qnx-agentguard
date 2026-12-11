#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# run-qemu-user.sh: runs the image with QEMU user-mode networking (no root, no bridge): 2 vCPU,
# 1 GB, KVM when /dev/kvm is usable. Forwards only 127.0.0.1:2222 -> 22 (ssh) and
# 127.0.0.1:7777 -> 7777 (agentd); nothing listens on other host addresses. The guest reaches the
# host at 10.0.2.2. QEMU_NIC picks the network card (default virtio-net-pci).
set -euo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/run-qemu-user.sh   (QEMU_NIC=<card>, QNX_IFS=<file>, QNX_DISK=<file>)"
    echo "Forwards 127.0.0.1:2222 -> 22 and 127.0.0.1:7777 -> 7777. Quit with Ctrl-A X."
    exit 0
fi
cd "$(dirname "$0")/.."
# verify on QNX: file names mkqnximage writes for a qemu image (R12.6)
IFS_FILE=${QNX_IFS:-output/image/output/ifs.bin}
DISK=${QNX_DISK:-output/image/output/disk-qemu.vmdk}
for f in "$IFS_FILE" "$DISK"; do
    [ -f "$f" ] || { echo "run-qemu-user.sh: $f not found; run scripts/build-image.sh or set QNX_IFS/QNX_DISK" >&2; exit 1; }
done
ACCEL=()
if [ -w /dev/kvm ]; then
    ACCEL=(-enable-kvm -cpu host)
else
    echo "run-qemu-user.sh: no usable /dev/kvm, running without KVM (slow)" >&2
fi
# verify on QNX: the NIC the image's network driver supports (R12.6); try QEMU_NIC=e1000 otherwise.
# verify on QNX: the image boots with -kernel <ifs> and the disk attached as IDE
exec qemu-system-x86_64 "${ACCEL[@]}" -smp 2 -m 1G -nographic \
    -kernel "$IFS_FILE" -drive file="$DISK",if=ide,id=drv0 \
    -netdev user,id=net0,hostfwd=tcp:127.0.0.1:2222-:22,hostfwd=tcp:127.0.0.1:7777-:7777 \
    -device "${QEMU_NIC:-virtio-net-pci}",netdev=net0
