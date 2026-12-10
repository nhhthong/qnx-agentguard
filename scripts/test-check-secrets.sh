#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Smoke test for check-secrets.sh: clean repo passes, each kind of leak fails.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
tmp=$(mktemp -d); trap 'rm -rf "$tmp"' EXIT
fail=0
expect() { # expect <0|1> <label>
    if "$here/check-secrets.sh" "$tmp" >/dev/null; then got=0; else got=1; fi
    if [ "$got" = "$1" ]; then echo "ok   check-secrets: $2"; else echo "FAIL check-secrets: $2"; fail=1; fi
}
git -C "$tmp" init -q
echo "hello" > "$tmp/readme.txt"; git -C "$tmp" add readme.txt
expect 0 "clean tree passes"
echo "x" > "$tmp/llm.key"; git -C "$tmp" add llm.key
expect 1 "tracked .key fails"
git -C "$tmp" rm -q --cached llm.key
mkdir -p "$tmp/config"; echo "model = x" > "$tmp/config/llm.conf"; git -C "$tmp" add -f config/llm.conf
expect 1 "tracked config/llm.conf fails"
git -C "$tmp" rm -q --cached config/llm.conf
printf 'key = %s%s\n' "sk-" "abcdefghijklmnopqrstuvwxyz" > "$tmp/leak.txt"; git -C "$tmp" add leak.txt
expect 1 "sk- string fails"
printf 'Authorization: %s %s\n' "Bearer" "abcdefghijklmnopqrstuvwxyz0123" > "$tmp/leak.txt"; git -C "$tmp" add leak.txt
expect 1 "Bearer token fails"
exit $fail
