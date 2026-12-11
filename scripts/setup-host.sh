#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# setup-host.sh: prepares Ubuntu 24.04 on WSL2 for AgentGuard (docs/SPEC.md, "Windows 11 + WSL2"):
# apt packages, a Python venv in .venv with host/requirements.txt, an SSH key for the QEMU image,
# and a warning when KVM is missing. Run it from anywhere; it works in the repository root.
set -euo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/setup-host.sh"
    echo "Installs apt packages, creates .venv, makes ~/.ssh/id_ed25519 if missing, checks /dev/kvm."
    exit 0
fi
cd "$(dirname "$0")/.."
sudo apt-get update
sudo apt-get install -y build-essential libssl-dev openssl python3-venv qemu-system-x86 openssh-client curl
python3 -m venv .venv
.venv/bin/pip install -r host/requirements.txt
if [ ! -f "$HOME/.ssh/id_ed25519" ]; then
    mkdir -p "$HOME/.ssh" && chmod 700 "$HOME/.ssh"
    # For the local QEMU image only; add a passphrase with ssh-keygen -p if you want one.
    ssh-keygen -t ed25519 -N "" -C "agentguard-qemu" -f "$HOME/.ssh/id_ed25519"
fi
if [ ! -w /dev/kvm ]; then
    echo "setup-host.sh: WARNING: /dev/kvm is missing or not writable. QEMU will be very slow."
    echo "  Set nestedVirtualization=true in %UserProfile%\\.wslconfig, run 'wsl --shutdown',"
    echo "  and add yourself to the kvm group (sudo usermod -aG kvm \$USER)."
fi
echo "setup-host.sh: done. Next: install QNX SDP 8.0 into ~/qnx800, then scripts/install-sdp.sh"
