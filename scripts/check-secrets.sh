#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Fails when git tracks a key file, secrets/, llm.conf (any folder), or a string that looks like an API key.
set -euo pipefail
cd "${1:-.}"
status=0
bad_paths=$(git ls-files | grep -E '(\.key$|(^|/)secrets/|(^|/)llm\.conf$)' || true)
if [ -n "$bad_paths" ]; then
    echo "check-secrets: tracked secret files:"; echo "$bad_paths"; status=1
fi
# The two key patterns are split so this file does not match itself.
pat_sk='sk''-[A-Za-z0-9_-]{20,}'
pat_bearer='Bearer'' [A-Za-z0-9._~+/-]{20,}'
hits=$(git ls-files -z | xargs -0 -r grep -IEln -e "$pat_sk" -e "$pat_bearer" -- 2>/dev/null || true)
if [ -n "$hits" ]; then
    echo "check-secrets: files with key-like strings:"; echo "$hits"; status=1
fi
[ $status -eq 0 ] && echo "check-secrets: clean"
exit $status
