#!/usr/bin/env bash
# Tests scripts/audit.awk: every line of must-flag.cpp is caught, no line of must-pass.cpp is.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
AUDIT=../../scripts/audit.awk

expected="$(seq 2 "$(wc -l < must-flag.cpp)")"
flagged="$( (awk -f "$AUDIT" must-flag.cpp 2>&1 || true) | sed -n 's/^AUDIT FAIL: [^:]*:\([0-9]*\):.*/\1/p')"
if ! diff <(echo "$expected") <(echo "$flagged"); then
  echo "FAIL: lines of must-flag.cpp marked < were missed" >&2
  exit 1
fi
if ! awk -f "$AUDIT" must-pass.cpp; then
  echo "FAIL: false positives in must-pass.cpp" >&2
  exit 1
fi
echo "audit tests passed"
