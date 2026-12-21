---
name: rust-safe-cpp
description: >-
  Enforces Rust-like memory, lifetime, and type safety in C++26 projects using
  strict GCC flags, Meson/Ninja, sanitizers, static analysis, value semantics,
  and Result-based error handling. Use whenever creating, scaffolding, writing,
  refactoring, or reviewing C++ code where memory safety and modern C++26
  discipline are desired.
---

# Rust-Like Memory Safety in C++26

Write C++26 with Rust's safety mindset: make invalid states unrepresentable,
enforce single ownership and explicit lifetimes, eliminate raw memory
management, handle errors via values, and rely on compiler/sanitizer/analyzer
enforcement rather than human vigilance.

## Scope

- **New projects**, or when the user asks for it: apply everything below,
  including the GCC, Meson, and C++26 toolchain.
- **Existing projects**: don't change the build system, compiler, or language
  standard unless asked. Apply the ownership, lifetime, error-handling, and type
  rules within the project's standard and conventions, and run the parts of the
  verification gate that its tooling supports. Say which parts you couldn't run.

## Quick Reference: Rust to C++26 Mapping

| Rust Concept | C++26 Equivalent | Avoid |
| :--- | :--- | :--- |
| Value / Move (affine) | Value `T` + `std::move` (never read moved-from) | Raw pointers, manual copy/move |
| `Box<T>` | `std::unique_ptr<T>` (`std::make_unique`; still nullable!) | `new` / `delete`, `malloc` / `free` |
| `Arc<T>` | `std::shared_ptr<T>` (last resort; `weak_ptr` for cycles) | Shared ownership by default |
| `&T` / `&mut T` | `const T&` / `T&` (non-null borrow) | Raw `T*` for non-null params |
| `&[T]` / `&mut [T]` | `std::span<const T>` / `std::span<T>` | `(T*, size_t)` pairs, raw arrays |
| `&str` | `std::string_view` | `const char*` (outside C FFI) |
| `[T; N]` / `Vec<T>` | `std::array<T, N>` / `std::vector<T>` / `std::inplace_vector<T, N>` | C arrays `T a[N]`, VLAs |
| `Option<T>` / `Option<&T>` | `std::optional<T>` / `std::optional<T&>` (C++26) | Nullable `T*`, sentinel values |
| `Result<T, E>` | `std::expected<T, E>` + `[[nodiscard]]` | Throwing exceptions, out-params |
| `enum` + `match` | `std::variant<...>` + `std::visit` (`overloaded`), or `enum class` + `-Wswitch-enum` | Untagged `union`, RTTI downcasts, catch-all `default:` |
| `saturating_*` / checked int | C++26 `std::saturating_add` / `std::saturating_cast`, `std::cmp_less`, `std::in_range` | Raw narrowing casts, unchecked signed overflow |
| `println!` / `format!` | `std::print`, `std::println`, `std::format` (`<print>`, `<format>`) | `printf`/`sprintf`, stateful `<iostream>` |
| Byte reinterpretation | `std::bit_cast`, `std::as_bytes`, `std::as_writable_bytes` | `reinterpret_cast`, `union` type-punning |
| Traits | C++20/26 `concepts` + templates | Deep inheritance hierarchies |
| `Mutex<T>` | Owning `Guarded<T>` wrapper + `std::scoped_lock` | Uncoupled mutex + raw fields |
| `unsafe { ... }` FFI | Isolated FFI wrapper module with RAII deleters | Raw pointers leaking into app code |

## Non-Negotiable Coding Rules

1. **Toolchain & Standard** (see [Scope](#scope) for existing projects): Target **C++26** (`-std=c++26`) with **GCC** and
   **Meson/Ninja**. Treat all strict warnings as errors (`-Werror`), including
   `-Wswitch-enum` (exhaustive enum matching), `-ftrivial-auto-var-init=zero`
   (or `=pattern` in debug), and `-D_GLIBCXX_ASSERTIONS` (runtime bounds and
   precondition traps). See [Toolchain & Meson Setup](./references/toolchain-meson.md).
2. **Zero Manual Memory Management**: Never write `new`, `delete`, `new[]`,
   `delete[]`, `malloc`, `calloc`, `realloc`, or `free`. Restrict raw pointers
   and `reinterpret_cast` strictly to thin C/C++ library FFI wrappers. Remember
   `std::unique_ptr` is still nullable (especially after `std::move`): pass
   borrowed objects as `const T&`/`T&`, never `const std::unique_ptr<T>&`. See
   [C/C++ FFI Boundaries](./references/ffi-interop.md).
3. **Rule of Zero Over Blind Rule of Five**: Compose RAII members so domain
   types define **no** custom destructor, copy, or move operations. Only write
   special member functions inside tiny, dedicated resource-handle classes
   (prefer move-only handles: `= delete` copy operations).
4. **Immutability, Initialization & Compile-Time First**: Default to `const` on
   local variables, reference parameters, and member functions, but not on
   by-value sink parameters or locals that are later moved from or returned
   (moving from a `const` object silently copies it). Always initialize
   variables (`T x{};`). Mark pure computations `constexpr` or `consteval`.
   Make single-argument constructors `explicit`.
5. **Safe Arithmetic, Formatting & Binary Parsing**:
   - Use C++26 saturation ops (`std::saturating_add`, `std::saturating_sub`,
     `std::saturating_mul`, `std::saturating_cast`; named `std::add_sat` and so on
     in older libraries) and safe comparisons (`std::cmp_less`, `std::in_range`)
     when operating on sizes or untrusted integers.
   - Use `<print>` / `<format>` (`std::print`, `std::println`, `std::format`)
     instead of `printf`/`sprintf`/`snprintf` or stateful `<iostream>`.
   - Use `std::bit_cast` and `std::as_bytes` / `std::as_writable_bytes` for
     binary serialization — never `reinterpret_cast` or `union` type-punning.
6. **No Null, Soft Ban on Exceptions**:
   - Represent absence with `std::optional<T>` (never `nullptr`).
   - Do not `throw` in project code. Mark a function `noexcept` only when nothing
     in it can throw, allocation included: an exception that reaches a `noexcept`
     boundary terminates the program. Running out of memory is treated as fatal,
     not as a recoverable `Error`.
   - Keep standard library compatibility (do **not** force `-fno-exceptions`
     unless the project explicitly opts in). Catch and convert third-party or
     STL exceptions to `std::expected` at module boundaries.
7. **Result-Pattern Construction**: Never construct half-valid "zombie" objects
   or throw from constructors. Make constructors private (or passkey-gated) and
   expose `[[nodiscard]] static auto create(...) -> std::expected<T, Error>`,
   `noexcept` only if it doesn't allocate.
   See [C++26 Safe Patterns](./references/patterns-cpp26.md).
8. **Safe Containers, Views & Lifetimes**:
   - Store contiguous data in `std::array`, `std::vector`, or C++26
     `std::inplace_vector` — never raw arrays or pointer arithmetic.
   - Pass read-only/borrowed slices as `std::span` and `std::string_view`.
   - **Lifetime discipline**: Never return a `std::span`, `std::string_view`, or
     reference to a local or temporary. Never retain references/iterators across
     container mutations. Do not assume `std::string_view::data()` is
     NUL-terminated.
   - **Lambda captures**: Ban `[&]` and `[=]` on any escaping or stored lambda
     (threads, callbacks, stored functors); capture explicitly by value/move.
     Reserve `[&]` strictly for synchronous in-place calls (algorithms, IILEs).
   - **Move discipline**: Treat moved-from objects as consumed/dead; never read
     them again (except assigning a new value or letting them destruct).
9. **Composition Over Inheritance**:
   - Prefer value composition, `std::variant` + exhaustive `std::visit`, and
     exhaustive `enum class` `switch` (no catch-all `default:`) for closed sets.
     End such a `switch` with `std::abort()`, never `std::unreachable()`, and
     convert untrusted integers to enums only through a checked function.
   - Prefer `concepts` for static polymorphism.
   - When runtime open polymorphism is truly required, keep hierarchies flat
     (1-level pure-virtual interface with `virtual ~Interface() = default;` and
     `final` concrete implementations).

## Workflow

### When Scaffolding or Modifying a Project

1. Read [Toolchain & Meson Setup](./references/toolchain-meson.md) and configure
   `meson.build` with GCC C++26, the strict warning set, hardened stdlib
   assertions, and `.clang-tidy`.
2. Structure code so any raw-pointer C/C++ library interop is confined to a
   dedicated wrapper module following [C/C++ FFI Boundaries](./references/ffi-interop.md).
3. Implement domain types using value semantics, Rule of Zero, `std::expected`
   factories, and `std::variant` / `concepts` per
   [C++26 Safe Patterns](./references/patterns-cpp26.md).

### Mandatory Verification Loop

Never rely on manual review alone. Before declaring a C++ change complete, run
the bundled verification gate from the project root:

```bash
bash <skill-dir>/scripts/verify.sh
```

(Pass `--tsan` for multithreaded projects to also run the ThreadSanitizer build.)
See [scripts/verify.sh](./scripts/verify.sh) for flags and environment overrides.
It needs GCC 14, Meson 1.3, and clang-tidy 19 or newer. The gate enforces:

1. **Forbidden-Token Audit**: Zero occurrences of `new`, `delete`, `malloc`,
   `calloc`, `realloc`, `aligned_alloc`, `free`, `throw`, `reinterpret_cast`, or
   the `printf` family outside isolated `ffi/` boundary code. A line with a
   `// SAFETY: <reason>` comment is exempt; use that only when the user agrees the
   code can't live in `ffi/`. This is a fast, line-based backstop for clang-tidy,
   which checks the parsed code.
2. **Strict Compiler Build (ASan + UBSan)** with strict `ASAN_OPTIONS` and
   `UBSAN_OPTIONS`.
3. **Static Analysis**: `clang-tidy` (zero warnings) and `cppcheck` (zero findings)
   over the `src/` and `include/` translation units in
   `build-san/compile_commands.json`. Project-wide cppcheck style suppressions go in
   `.cppcheck-suppressions`.
4. **Concurrency Check (`--tsan`)**: Separate ThreadSanitizer build & test pass.

Separately from the gate:

- **Fuzzing (Parsers & FFI)**: Any parser, deserializer, or C FFI boundary
  should also have a fuzz harness run under ASan+UBSan. See
  [Toolchain & Meson Setup](./references/toolchain-meson.md#6-fuzzing-parsers--ffi-boundaries).

## Scripts & References

- [Verification Script](./scripts/verify.sh) and its [Forbidden-Token Audit](./scripts/audit.awk)
- [Toolchain, Meson, GCC Flags & Static Analysis](./references/toolchain-meson.md)
- [C++26 Safe Idioms, Ownership & Lifetime Patterns](./references/patterns-cpp26.md)
- [Safe C/C++ Library FFI Wrappers](./references/ffi-interop.md)
