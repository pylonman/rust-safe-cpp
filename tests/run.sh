#!/usr/bin/env bash
# Tests the skill: the audit, the code in the references, and the gate on the example project.
# Takes CXX and CLANG_TIDY from the environment, as scripts/verify.sh does.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"

bash audit/run.sh
python3 check_docs.py
bash ../scripts/verify.sh --project example-project --tsan
