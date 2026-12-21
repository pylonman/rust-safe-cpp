# rust-safe-cpp

A [Claude Code](https://code.claude.com/docs/en/skills) skill for writing C++26 with Rust-like
memory, lifetime and type safety: strict GCC warnings as errors, Meson/Ninja, hardened standard
library assertions, sanitizers, clang-tidy and cppcheck, value semantics and the Rule of Zero, and
`std::expected`-based error handling instead of exceptions.

## Contents

| File | What it holds |
|---|---|
| `SKILL.md` | The rules and workflow Claude follows, with a Rust-to-C++26 mapping |
| `references/toolchain-meson.md` | GCC flags, Meson setup, sanitizers, static analysis, fuzzing |
| `references/patterns-cpp26.md` | Safe C++26 idioms: ownership, lifetimes, factories, variants |
| `references/ffi-interop.md` | Confining raw pointers to thin C/C++ library wrappers |
| `scripts/verify.sh` | The verification gate: an audit for forbidden tokens, ASan/UBSan build and tests, clang-tidy, cppcheck, and optional TSan |
| `scripts/audit.awk` | The forbidden-token audit, run by `verify.sh` |
| `tests/` | Tests for the audit, the docs and the gate, with an example project |

## Installing

Clone it into your personal skills folder:

```bash
git clone https://github.com/pylonman/rust-safe-cpp ~/.claude/skills/rust-safe-cpp
```

Or clone it anywhere and link it there:

```bash
ln -s /path/to/rust-safe-cpp ~/.claude/skills/rust-safe-cpp
```

For a single project, put it in the project's `.claude/skills/rust-safe-cpp` instead.

Claude Code picks it up without a restart (`/skills` lists it). Claude uses it when it writes,
reviews or sets up C++ code, or you can invoke it with `/rust-safe-cpp`.

## The verification gate

From a Meson project's root:

```bash
bash ~/.claude/skills/rust-safe-cpp/scripts/verify.sh            # everything
bash ~/.claude/skills/rust-safe-cpp/scripts/verify.sh --tsan     # also ThreadSanitizer
bash ~/.claude/skills/rust-safe-cpp/scripts/verify.sh --help     # the options
```

It checks the code under `src/` and `include/`. cppcheck fails on every finding, style advice
included; a project that deliberately declines some advice lists those IDs, one per line, in a
`.cppcheck-suppressions` file at its root.

It needs Linux with Bash 4 or newer, GCC 14, Meson 1.3, clang-tidy 19 (or newer versions of
these), Ninja, Python 3 (which Meson needs anyway) and cppcheck. `CXX` and `CLANG_TIDY` choose
differently named tools:

```bash
CXX=g++-14 CLANG_TIDY=clang-tidy-19 bash ~/.claude/skills/rust-safe-cpp/scripts/verify.sh
```

Older clang-tidy versions are refused, because they ignore the recommended `.clang-tidy` without
failing.

## Testing the skill itself

```bash
bash tests/run.sh
```

This tests the audit, checks that the templates and code in `references/` match
`tests/example-project`, and runs the whole gate on that project. When you change a code block in
the references, change the example project too. CI runs the same script.
