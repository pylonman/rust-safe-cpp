#!/usr/bin/env bash
# Verification & safety audit gate for rust-safe-cpp projects.
# Usage: bash verify.sh [--project DIR] [--tsan] [--skip-tidy] [--skip-cppcheck] [--skip-audit]
# Checks the code under src/ and include/; cppcheck also reads .cppcheck-suppressions if present.

set -euo pipefail

PROJECT_DIR="."
RUN_TSAN=0
SKIP_TIDY=0
SKIP_CPPCHECK=0
SKIP_AUDIT=0
SRC_DIRS=("src" "include")

while [[ $# -gt 0 ]]; do
  case "$1" in
    --project)
      PROJECT_DIR="$2"
      shift 2
      ;;
    --tsan)
      RUN_TSAN=1
      shift
      ;;
    --skip-tidy)
      SKIP_TIDY=1
      shift
      ;;
    --skip-cppcheck)
      SKIP_CPPCHECK=1
      shift
      ;;
    --skip-audit)
      SKIP_AUDIT=1
      shift
      ;;
    -h|--help)
      sed -n '2,5p' "$0"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 2
      ;;
  esac
done

cd "$PROJECT_DIR"

if [[ ! -f "meson.build" ]]; then
  echo "ERROR: meson.build not found in $(pwd)" >&2
  exit 1
fi

CXX="${CXX:-g++}"
export CXX

echo "==> [1/4] Meson GCC build + ASan/UBSan tests (build-san)"
if [[ -d "build-san" ]]; then
  meson setup build-san --reconfigure \
    -Dbuildtype=debug \
    -Db_sanitize=address,undefined \
    -Db_lundef=false
else
  meson setup build-san \
    -Dbuildtype=debug \
    -Db_sanitize=address,undefined \
    -Db_lundef=false
fi

meson compile -C build-san

ASAN_OPTIONS="detect_stack_use_after_return=1:strict_string_checks=1:detect_invalid_pointer_pairs=2:check_initialization_order=1" \
UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1" \
meson test -C build-san --print-errorlogs

if [[ "$SKIP_TIDY" -eq 0 ]]; then
  echo "==> [2/4] clang-tidy static analysis (warnings are errors)"
  if ! command -v clang-tidy >/dev/null 2>&1; then
    echo "ERROR: clang-tidy not found (pass --skip-tidy to bypass)" >&2
    exit 1
  fi
  # The translation units under the source directories, from the compilation database. Meson
  # records them relative to the build directory ("../src/x.cpp"), so they are resolved first;
  # files for other platforms aren't in the database and are left out.
  mapfile -t tidy_files < <(python3 - build-san/compile_commands.json "${SRC_DIRS[@]}" <<'PY'
import json, os, sys
db, dirs = sys.argv[1], sys.argv[2:]
roots = [os.path.join(os.path.realpath(d), "") for d in dirs]
seen = set()
for entry in json.load(open(db)):
    path = os.path.realpath(os.path.join(entry["directory"], entry["file"]))
    if path not in seen and any(path.startswith(r) for r in roots):
        seen.add(path)
        print(path)
PY
  )
  if [[ ${#tidy_files[@]} -eq 0 ]]; then
    echo "ERROR: no source files of ${SRC_DIRS[*]} in build-san/compile_commands.json" >&2
    exit 1
  fi
  echo "    ${#tidy_files[@]} files"
  # One clang-tidy per file, in parallel; xargs fails if any of them does.
  printf '%s\0' "${tidy_files[@]}" | xargs -0 -n 1 -P "$(nproc 2>/dev/null || echo 4)" \
    clang-tidy -p build-san --quiet --warnings-as-errors='*' \
      --extra-arg=-Wno-unknown-warning-option \
      --extra-arg=-Wno-ignored-optimization-argument
else
  echo "==> [2/4] Skipping clang-tidy (--skip-tidy)"
fi

if [[ "$SKIP_CPPCHECK" -eq 0 ]]; then
  echo "==> [3/4] cppcheck static analysis"
  if command -v cppcheck >/dev/null 2>&1; then
    # Only the source directories (as for clang-tidy), and the project's own suppressions, one
    # per line in .cppcheck-suppressions (such as style advice it deliberately doesn't take).
    cppcheck_args=()
    for d in "${SRC_DIRS[@]}"; do
      [[ -d "$d" ]] && cppcheck_args+=("--file-filter=$d/*")
    done
    if [[ -f ".cppcheck-suppressions" ]]; then
      cppcheck_args+=("--suppressions-list=.cppcheck-suppressions")
    fi
    cppcheck \
      --project=build-san/compile_commands.json \
      --enable=warning,style,performance,portability \
      --std=c++26 \
      --inline-suppr \
      --suppress=missingIncludeSystem \
      --error-exitcode=1 \
      --check-level=exhaustive \
      --quiet \
      -i build-san \
      "${cppcheck_args[@]}"
  else
    echo "ERROR: cppcheck not found (pass --skip-cppcheck to bypass)" >&2
    exit 1
  fi
else
  echo "==> [3/4] Skipping cppcheck (--skip-cppcheck)"
fi

if [[ "$RUN_TSAN" -eq 1 ]]; then
  echo "==> [TSan] Meson GCC build + ThreadSanitizer tests (build-tsan)"
  if [[ -d "build-tsan" ]]; then
    meson setup build-tsan --reconfigure \
      -Dbuildtype=debugoptimized \
      -Db_sanitize=thread \
      -Db_lundef=false
  else
    meson setup build-tsan \
      -Dbuildtype=debugoptimized \
      -Db_sanitize=thread \
      -Db_lundef=false
  fi
  meson compile -C build-tsan
  TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" \
  meson test -C build-tsan --print-errorlogs
fi

if [[ "$SKIP_AUDIT" -eq 0 ]]; then
  echo "==> [4/4] Forbidden-token safety audit (excluding */ffi/*)"
  existing_dirs=()
  for d in "${SRC_DIRS[@]}"; do
    [[ -d "$d" ]] && existing_dirs+=("$d")
  done

  if [[ ${#existing_dirs[@]} -gt 0 ]]; then
    mapfile -t audit_files < <(
      find "${existing_dirs[@]}" -type f \
        \( -name '*.cpp' -o -name '*.cc' -o -name '*.cxx' -o -name '*.hpp' -o -name '*.hh' -o -name '*.h' \) \
        ! -path '*/ffi/*'
    )

    if [[ ${#audit_files[@]} -gt 0 ]]; then
      awk '
        BEGIN { violations = 0; in_block = 0 }
        FNR == 1 { in_block = 0 }
        {
          raw = $0
          # Allow explicitly audited lines marked with // SAFETY:
          if (raw ~ /\/\/[[:space:]]*SAFETY:/) next

          line = raw
          # Strip block comments
          if (in_block) {
            if (sub(/^.*\*\//, "", line)) {
              in_block = 0
            } else {
              next
            }
          }
          while (match(line, /\/\*/)) {
            before = substr(line, 1, RSTART - 1)
            rest = substr(line, RSTART + 2)
            if (match(rest, /\*\//)) {
              line = before " " substr(rest, RSTART + 2)
            } else {
              line = before
              in_block = 1
              break
            }
          }
          # Strip single-line comments and string literals
          sub(/\/\/.*$/, "", line)
          gsub(/"([^"\\]|\\.)*"/, "\"\"", line)

          reason = ""
          if (line ~ /(^|[^[:alnum:]_])(malloc|calloc|realloc|free)[[:space:]]*\(/) {
            reason = "C manual allocator (malloc/calloc/realloc/free)"
          } else if (line ~ /(^|[^[:alnum:]_.:>])new([[:space:]]*\[|[[:space:]]+[[:alpha:]_(])/) {
            reason = "raw new expression"
          } else if (line ~ /(^|[^[:alnum:]_.:>=])delete([[:space:]]*\[|[[:space:]]+[[:alpha:]_(])/ && line !~ /=[[:space:]]*delete([^[:alnum:]_]|$)/) {
            reason = "raw delete expression"
          } else if (line ~ /(^|[^[:alnum:]_])throw([[:space:]]|;|$)/) {
            reason = "throw expression (use std::expected)"
          } else if (line ~ /(^|[^[:alnum:]_])reinterpret_cast[[:space:]]*</) {
            reason = "reinterpret_cast outside ffi/ (use std::bit_cast or std::as_bytes)"
          } else if (line ~ /(^|[^[:alnum:]_])(printf|sprintf|snprintf|vsprintf|vsnprintf)[[:space:]]*\(/) {
            reason = "unsafe C printf family (use std::print/std::format)"
          }

          if (reason != "") {
            printf("AUDIT FAIL: %s:%d: %s\n    %s\n", FILENAME, FNR, reason, raw) > "/dev/stderr"
            violations++
          }
        }
        END {
          if (violations > 0) {
            printf("Found %d forbidden-token violation(s).\n", violations) > "/dev/stderr"
            exit 1
          }
        }
      ' "${audit_files[@]}"
    fi
  fi
else
  echo "==> [4/4] Skipping forbidden-token audit (--skip-audit)"
fi

echo "==> All rust-safe-cpp verification checks passed."
