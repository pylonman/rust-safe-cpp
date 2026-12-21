# Forbidden-token audit, run by verify.sh over the project's non-ffi sources.
# Usage: awk -f audit.awk FILE...   (exits 1 if anything is found)
#
# A line-based backstop for the clang-tidy checks: it knows nothing of macros or raw string
# literals. A line with a "// SAFETY: reason" comment is exempt.
BEGIN { violations = 0; in_block = 0 }
FNR == 1 { in_block = 0 }
{
  raw = $0
  if (raw ~ /\/\/[[:space:]]*SAFETY:/) next

  line = raw
  # Inside a block comment: drop text up to the first "*/" (index(), not a greedy regex).
  if (in_block) {
    p = index(line, "*/")
    if (p == 0) next
    line = substr(line, p + 2)
    in_block = 0
  }
  # Strip string and character literals FIRST, so "src/*.cpp" can't open a fake comment.
  gsub(/"([^"\\]|\\.)*"/, "\"\"", line)
  gsub(/'([^'\\]|\\.)'/, "' '", line)
  # Then block comments, then line comments.
  while ((p = index(line, "/*")) > 0) {
    rest = substr(line, p + 2)
    q = index(rest, "*/")
    if (q > 0) {
      line = substr(line, 1, p - 1) " " substr(rest, q + 2)
    } else {
      line = substr(line, 1, p - 1)
      in_block = 1
      break
    }
  }
  sub(/\/\/.*$/, "", line)
  # Deleted functions are not delete expressions: "= delete;" and C++26 "= delete("reason")".
  gsub(/=[[:space:]]*delete[[:space:]]*(\([[:space:]]*""[[:space:]]*\))?/, "=", line)

  reason = ""
  if (line ~ /(^|[^[:alnum:]_.>])(malloc|calloc|realloc|aligned_alloc|free)[[:space:]]*\(/) {
    reason = "C manual allocator (malloc/calloc/realloc/aligned_alloc/free)"
  } else if (line ~ /(^|[^[:alnum:]_])new([[:space:]]*[\[(]|[[:space:]]+[[:alpha:]_:])/) {
    reason = "raw new expression"
  } else if (line ~ /(^|[^[:alnum:]_])delete([[:space:]]*[\[(]|[[:space:]]+[[:alpha:]_:*(])/) {
    reason = "raw delete expression"
  } else if (line ~ /(^|[^[:alnum:]_])throw([^[:alnum:]_]|$)/) {
    reason = "throw expression (use std::expected)"
  } else if (line ~ /(^|[^[:alnum:]_])reinterpret_cast[[:space:]]*</) {
    reason = "reinterpret_cast outside ffi/ (use std::bit_cast or std::as_bytes)"
  } else if (line ~ /(^|[^[:alnum:]_.>])(printf|sprintf|snprintf|vsprintf|vsnprintf)[[:space:]]*\(/) {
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
