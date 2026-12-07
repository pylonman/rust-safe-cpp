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
| `scripts/verify.sh` | The verification gate: ASan/UBSan build and tests, clang-tidy, cppcheck, optional TSan, and an audit for forbidden tokens |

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

It needs GCC, Meson, Ninja, Python 3 (which Meson needs anyway), clang-tidy and cppcheck.
