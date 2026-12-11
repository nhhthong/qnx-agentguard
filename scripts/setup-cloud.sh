#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# setup-cloud.sh: the short setup for a Claude Code cloud VM or CI (docs/SPEC.md, "Claude Code cloud").
set -euo pipefail
if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
    echo "usage: scripts/setup-cloud.sh"
    echo "Installs the C toolchain and OpenSSL headers, then host/requirements.txt."
    exit 0
fi
cd "$(dirname "$0")/.."
sudo apt-get update && sudo apt-get install -y build-essential libssl-dev openssl
pip install -r host/requirements.txt
