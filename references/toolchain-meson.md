# Toolchain, Meson, GCC Flags & Static Analysis

Use GCC with C++26, Meson + Ninja, runtime sanitizers, libstdc++ assertions,
and automated static analysis (`clang-tidy`, `cppcheck`) as mandatory gates.

Minimum versions: **GCC 14** (Meson rejects `cpp_std=c++26` with older ones),
**Meson 1.3**, **clang-tidy 19** (see [section 4](#4-clang-tidy-configuration-clang-tidy)),
and a `cppcheck` that accepts `--std=c++26` (2.13 does). clang-tidy parses GCC's
standard library headers, so keep it about as recent as the GCC.

## 1. Strict GCC Compiler Flags

Apply the full baseline warning set to every project target (keep third-party
subprojects isolated via `include_directories(..., is_system: true)` so strict
warnings never get downgraded for project code):

```text
-Wall -Wextra -Wpedantic -Werror
-Wconversion -Wsign-conversion -Wdouble-promotion
-Wnon-virtual-dtor -Woverloaded-virtual -Wsuggest-override -Wshadow
-Wold-style-cast -Wcast-align -Wcast-qual -Wunused -Wformat=2
-Wnull-dereference -Wmisleading-indentation
-Wduplicated-cond -Wduplicated-branches -Wlogical-op -Wuseless-cast
```

### Recommended Memory & Hardening Additions

Add these GCC flags alongside the baseline:

- `-D_GLIBCXX_ASSERTIONS` — Enables libstdc++ bounds and precondition checks on
  `std::vector`, `std::array`, `std::span`, `std::string_view`, `std::optional`,
  `std::expected`, and `std::unique_ptr` (low overhead; safe to keep in
  release builds too).
- `-Wswitch-enum` — Forces every `switch` on an `enum class` to handle every
  enumerator explicitly (even if a `default:` branch exists), replicating Rust's
  exhaustive `match`.
- `-ftrivial-auto-var-init=pattern` (debug) / `-ftrivial-auto-var-init=zero`
  (release) — Fills automatic stack variables deterministically: in debug, an
  uninitialized value is recognizable garbage; in release it never leaks old
  stack contents. Neither makes the read trap, so initializing at the
  declaration remains the real defence. (C++26 makes such a read "erroneous
  behavior" rather than undefined behavior.)
- `-Wdangling-pointer=2` — Stricter compile-time detection of pointers/views
  escaping local lifetimes.
- `-fstack-protector-strong` — Stack canary protection against buffer overflows.
- `-D_FORTIFY_SOURCE=3` — Compile-time and runtime buffer-size checks for C
  library calls (enable only when optimization is `-O2` or higher, and not in
  sanitizer builds).
- `-fanalyzer` — GCC's interprocedural static analyzer (catches UAF, double
  free, null deref). Run in a dedicated analysis build directory because it
  increases compile time.

Two flags to leave out of this set:

- `-fhardened` warns, and so fails under `-Werror`, wherever `_FORTIFY_SOURCE` is
  also set explicitly, as it is here and by some distributions' GCC.
- `-Wzero-as-null-pointer-constant` rejects valid `(a <=> b) < 0` code on GCC 14;
  clang-tidy's `modernize-use-nullptr` covers the same mistake.

## 2. Meson (`meson.build`) Template

Meson automatically generates `compile_commands.json` inside each build
directory and manages Ninja + sanitizers cleanly.

```meson
project(
  'my_safe_cpp_project',
  'cpp',
  version: '0.1.0',
  meson_version: '>=1.3.0',
  default_options: [
    'cpp_std=c++26',
    'warning_level=3',  # -Wall -Wextra -Wpedantic
    'werror=true',
    'buildtype=debugoptimized',
  ],
)

cpp = meson.get_compiler('cpp')

strict_gcc_flags = [
  '-Wconversion',
  '-Wsign-conversion',
  '-Wdouble-promotion',
  '-Wnon-virtual-dtor',
  '-Woverloaded-virtual',
  '-Wsuggest-override',
  '-Wshadow',
  '-Wold-style-cast',
  '-Wcast-align',
  '-Wcast-qual',
  '-Wunused',
  '-Wformat=2',
  '-Wnull-dereference',
  '-Wmisleading-indentation',
  '-Wduplicated-cond',
  '-Wduplicated-branches',
  '-Wlogical-op',
  '-Wuseless-cast',
  '-Wswitch-enum',
  '-Wdangling-pointer=2',
  '-fstack-protector-strong',
  '-D_GLIBCXX_ASSERTIONS',
]

if get_option('buildtype') == 'debug'
  strict_gcc_flags += ['-ftrivial-auto-var-init=pattern']
else
  strict_gcc_flags += ['-ftrivial-auto-var-init=zero']
endif

if cpp.get_id() == 'gcc'
  # Fail on a flag GCC doesn't know, so that a typo can't silently disable a check.
  foreach flag : strict_gcc_flags
    if not cpp.has_argument(flag)
      error('GCC does not accept @0@: misspelled, or GCC is too old'.format(flag))
    endif
  endforeach
  project_cpp_args = strict_gcc_flags
else
  warning('This project is tuned for GCC; unsupported flags are left out.')
  project_cpp_args = cpp.get_supported_arguments(strict_gcc_flags)
endif

# FORTIFY needs optimization, and hides errors from the sanitizers. Some distributions'
# GCC turns it on by default, so it is undefined first in either case.
if get_option('b_sanitize') != 'none'
  project_cpp_args += ['-U_FORTIFY_SOURCE']
elif get_option('optimization') in ['2', '3', 's']
  project_cpp_args += ['-U_FORTIFY_SOURCE', '-D_FORTIFY_SOURCE=3']
endif

add_project_arguments(project_cpp_args, language: 'cpp')

# Example library & test
core_lib = static_library(
  'core',
  files('src/core.cpp'),
  include_directories: include_directories('include'),
)

core_dep = declare_dependency(
  link_with: core_lib,
  include_directories: include_directories('include'),
)

unit_tests = executable(
  'unit_tests',
  files('tests/unit_tests.cpp'),
  dependencies: [core_dep],
)
test('unit_tests', unit_tests)
```

## 3. Build Configurations & Sanitizer Commands

Maintain separate build directories so ASan/UBSan, TSan, and Release builds do
not collide (ASan and TSan are mutually exclusive).

### Debug + ASan + UBSan + LSan (Default Dev & CI)

```bash
CXX=g++ meson setup build-san \
  -Dbuildtype=debug \
  -Db_sanitize=address,undefined \
  -Db_lundef=false

meson compile -C build-san

ASAN_OPTIONS="detect_stack_use_after_return=1:strict_string_checks=1:check_initialization_order=1" \
UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1" \
meson test -C build-san --print-errorlogs
```

### ThreadSanitizer (Required for Multithreaded Code)

```bash
CXX=g++ meson setup build-tsan \
  -Dbuildtype=debugoptimized \
  -Db_sanitize=thread \
  -Db_lundef=false

meson compile -C build-tsan
TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" \
meson test -C build-tsan --print-errorlogs
```

### Release Hardened Build

```bash
CXX=g++ meson setup build-release \
  -Dbuildtype=release \
  -Db_lto=true \
  -Db_pie=true

meson compile -C build-release
meson test -C build-release --print-errorlogs
```

### Optional GCC Static Analyzer Pass

```bash
CXX=g++ meson setup build-analyzer \
  -Dbuildtype=debug \
  -Dcpp_args="-fanalyzer"

meson compile -C build-analyzer
```

## 4. Clang-Tidy Configuration (`.clang-tidy`)

Place `.clang-tidy` at the repository root. It enforces Core Guidelines
ownership/bounds/type safety, use-after-move detection, and exception/null
hygiene.

```yaml
---
Checks: >-
  -*,
  bugprone-*,
  -bugprone-easily-swappable-parameters,
  clang-analyzer-*,
  concurrency-*,
  cppcoreguidelines-*,
  -cppcoreguidelines-avoid-magic-numbers,
  -cppcoreguidelines-pro-bounds-array-to-pointer-decay,
  misc-*,
  -misc-non-private-member-variables-in-classes,
  modernize-*,
  -modernize-use-trailing-return-type,
  performance-*,
  readability-*,
  -readability-magic-numbers,
  -readability-identifier-length
WarningsAsErrors: '*'
# Header paths reach clang-tidy as Meson's include paths give them ("../src/x.hpp" or
# absolute), so match the directory anywhere in the path, and leave out wrapped subprojects.
HeaderFilterRegex: '(^|/)(include|src)/'
ExcludeHeaderFilterRegex: '(^|/)subprojects/'
```

**clang-tidy 19 or newer is required.** Older versions don't know
`ExcludeHeaderFilterRegex`. They drop the whole file, run their default checks
instead (about a third as many), and still exit 0. `verify.sh` checks the version.

Setting `cppcoreguidelines-owning-memory.LegacyResourceProducers` or
`LegacyResourceConsumers` replaces the default list rather than adding to it, so
copy the defaults (`clang-tidy --dump-config`) into any extended list.

### Running `clang-tidy` with a GCC `compile_commands.json`

Because Meson generates GCC-specific flags (`-Wduplicated-cond`,
`-Wlogical-op`, etc.) in `compile_commands.json`, Clang's frontend may complain
about unknown GCC warning flags unless instructed to ignore them:

```bash
clang-tidy -p build-san --warnings-as-errors='*' \
  --extra-arg=-Wno-unknown-warning-option \
  --extra-arg=-Wno-ignored-optimization-argument \
  src/*.cpp
```

Meson records source paths relative to the build directory (`../src/x.cpp`), so
a `run-clang-tidy` file regex such as `'^(src|include)/'` matches nothing, and
it then reports success having checked no files. `scripts/verify.sh` takes the
file list from the database itself and fails when it is empty.

## 5. Cppcheck Configuration

Run `cppcheck` directly against Meson's compilation database:

```bash
cppcheck \
  --project=build-san/compile_commands.json \
  --enable=warning,style,performance,portability \
  --std=c++26 \
  --inline-suppr \
  --suppress=missingIncludeSystem \
  --error-exitcode=1 \
  --check-level=exhaustive \
  -i build-san \
  --file-filter='src/*' --file-filter='include/*' \
  --suppressions-list=.cppcheck-suppressions
```

`--error-exitcode=1` makes every finding fail, style advice included. A project
that deliberately declines a whole class of advice (for example
`useStlAlgorithm`, preferring plain loops) lists those IDs, one per line, in
`.cppcheck-suppressions` at its root; `verify.sh` uses that file when it exists.
Keep it to style IDs, never warnings about real defects.

If an FFI boundary legitimately requires a suppressed analyzer finding, use a
narrow, line-scoped suppression (`// NOLINTNEXTLINE(<exact-check>)` or
`// cppcheck-suppress <exact-id>`) with a one-line safety invariant comment
explaining why the operation is sound (analogous to Rust's `// SAFETY:`
comment).

## 6. Fuzzing (Parsers & FFI Boundaries)

ASan and UBSan only catch bugs on inputs your unit tests exercise. For any
parser, protocol decoder, deserializer, or C FFI boundary, add a fuzz harness
and run it under ASan+UBSan:

- **With AFL++ (works directly with GCC)**: Compile a thin `fuzz/` target that
  reads bytes from `stdin` (or `AFL_LOOP` persistent mode) and feeds them as a
  `std::span<const std::byte>` to your parser, built with `CXX=afl-g++` and
  `AFL_USE_ASAN=1 AFL_USE_UBSAN=1`.
- **With libFuzzer (Clang)**: Add a `LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)`
  entry point in `fuzz/` that immediately converts `(data, size)` into
  `std::span<const std::byte>` and invokes the parser under
  `-fsanitize=fuzzer,address,undefined`.
- Keep fuzz targets outside normal unit test runs (e.g., gated behind a Meson
  option `-Dfuzz=true`) and persist crash reproducers as regression unit tests.
