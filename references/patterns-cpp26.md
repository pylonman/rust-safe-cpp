# C++26 Safe Idioms, Ownership & Lifetime Patterns

Concrete C++26 patterns that replicate Rust's safety guarantees while keeping
code idiomatic and zero-overhead.

## Library Features to Check First

Some C++26 library features need a recent libstdc++. Unless the project already
uses them, check the feature-test macro (`#include <version>`) before relying on
them, and use the fallback otherwise:

| Feature | Available when | Fallback |
| :--- | :--- | :--- |
| `std::optional<T&>` | `__cpp_lib_optional >= 202506L` | `std::optional<std::reference_wrapper<T>>` |
| `std::inplace_vector` | `__cpp_lib_inplace_vector` is defined | `std::vector` with `reserve()`, or `std::array` and a count |
| `std::saturating_add`, `std::saturating_cast`, ... | `__cpp_lib_saturation_arithmetic >= 202603L` | The names before the rename: `std::add_sat`, `std::saturate_cast`, ... |
| `= delete("reason")` | GCC 15 | `= delete;` and a comment |

## 1. Result-Pattern Construction (`std::expected` + No Zombie Objects)

Never expose a throwing constructor or a two-phase `init()` method that leaves
objects in a half-constructed state. Gate construction behind a private
constructor (or private passkey tag) and validate invariants in a `create()`
factory returning `std::expected<T, Error>`.

A factory that allocates, like this one, is **not** `noexcept`: running out of
memory is not one of its `Error` values, and `std::bad_alloc` thrown inside a
`noexcept` function terminates the program.

```cpp
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

enum class ConfigError : std::uint8_t {
  EmptyHost,
  InvalidPort,
};

class Endpoint final {
public:
  [[nodiscard]] static auto create(std::string_view host, std::uint16_t port)
      -> std::expected<Endpoint, ConfigError> {
    if (host.empty()) {
      return std::unexpected{ConfigError::EmptyHost};
    }
    if (port == 0U) {
      return std::unexpected{ConfigError::InvalidPort};
    }
    return Endpoint{std::string{host}, port};
  }

  [[nodiscard]] auto host() const noexcept -> std::string_view { return host_; }
  [[nodiscard]] auto port() const noexcept -> std::uint16_t { return port_; }

private:
  explicit Endpoint(std::string host, std::uint16_t port) noexcept
      : host_{std::move(host)}, port_{port} {}

  std::string host_;
  std::uint16_t port_;
};
```

### Monadic Composition & Error Propagation

Prefer `.and_then()`, `.transform()`, `.or_else()`, and `.transform_error()` on
`std::expected` and `std::optional`, and annotate all error-returning functions
and error types with `[[nodiscard]]`:

```cpp
[[nodiscard]] auto parse_and_connect(std::string_view host, std::uint16_t port)
    -> std::expected<Session, AppError> {
  return Endpoint::create(host, port)
      .transform_error(to_app_error)
      .and_then([](const Endpoint& ep) { return Session::open(ep); });
}
```

## 2. Rule of Zero Over Blind Rule of Five

Domain types should compose RAII members (`std::string`, `std::vector`,
`std::unique_ptr`, small resource wrappers) and declare **zero** special member
functions. Declaring an empty destructor (`~Foo() {}`) disables implicit move
generation and silently degrades safety/performance.

```cpp
// GOOD: Rule of Zero — move, copy, and cleanup are all compiler-generated
struct Document {
  std::string title;
  std::vector<std::string> paragraphs;
};
```

Only implement special member functions inside a **dedicated low-level handle
class** that owns a single raw OS/C resource, and make it **move-only** (with
GCC 15 or newer, C++26 `= delete("reason")` gives clearer diagnostics):

```cpp
class FileDescriptor final {
public:
  FileDescriptor(const FileDescriptor&) = delete;  // unique ownership
  auto operator=(const FileDescriptor&) -> FileDescriptor& = delete;

  FileDescriptor(FileDescriptor&& other) noexcept
      : fd_{std::exchange(other.fd_, -1)} {}

  auto operator=(FileDescriptor&& other) noexcept -> FileDescriptor& {
    if (this != &other) {
      reset();
      fd_ = std::exchange(other.fd_, -1);
    }
    return *this;
  }

  ~FileDescriptor() noexcept { reset(); }
  // ...
private:
  void reset() noexcept;
  int fd_{-1};
};
```

## 3. Ownership, Borrowing & Lifetime Discipline

C++ lacks a borrow checker, so enforce these invariants strictly by convention
and static analysis:

- **Single Ownership Default & `std::unique_ptr` Nullability**: Hold data by
  value (`T`). Reach for `std::unique_ptr<T>` (`std::make_unique`) only for
  heap indirection, recursive types, or pointer-stable storage. Treat
  `std::shared_ptr<T>` as a last resort (like Rust's `Arc<T>`).
  - **Caveat**: Unlike Rust's `Box<T>`, `std::unique_ptr<T>` can still be
    null (default-constructed or after `std::move`). Never dereference without
    an established non-null invariant or explicit check, and never accept
    `const std::unique_ptr<T>&` as a function parameter — accept `const T&` or
    `T&` when borrowing, or `std::unique_ptr<T>` by value when transferring
    ownership.
- **Non-Null Borrows**: Pass borrowed objects as `const T&` (shared borrow) or
  `T&` (mutable borrow). Never use `T*` when null is invalid.
- **Optional Borrows (C++26)**: Use `std::optional<const T&>` /
  `std::optional<T&>` (C++26) instead of nullable raw pointers. If the target
  stdlib version lacks `std::optional<T&>`, use
  `std::optional<std::reference_wrapper<const T>>`.
- **Views (`std::span`, `std::string_view`)**:
  - Use as **function parameters** for non-owning contiguous/string views.
  - Avoid storing `std::span` or `std::string_view` as long-lived struct fields
    unless the owning buffer's lifetime strictly outlives the struct (document
    the lifetime invariant explicitly).
  - Never return a `std::span`, `std::string_view`, or reference bound to a
    local variable or temporary parameter.
  - Never pass `sv.data()` directly to a C API expecting a NUL-terminated string
    (`std::string_view` is not guaranteed NUL-terminated).
- **Lambda Capture Lifetimes**:
  - **Ban `[&]` and `[=]`** on any lambda that can outlive the current stack
    frame (passed to `std::jthread`, callbacks, `std::function`, async tasks, or
    stored in structs). Capture explicitly by value or init-capture move
    (`[cfg = std::move(cfg), id]`). Note that `[=]` silently captures `this` by
    pointer in member functions — never use it for escaping lambdas.
  - Reserve `[&]` strictly for synchronous, in-place calls (`std::ranges`
    algorithms, `std::visit`, IILEs).
- **Aliasing & Invalidation**: Do not hold references, iterators, or spans into
  a `std::vector` or associative container while mutating that container.
- **Affine Move Discipline**: Once `std::move(x)` is executed, treat `x` as
  consumed/dead. Never read `x` again (enforced by `bugprone-use-after-move`).
  Sink parameters that will be stored should be passed by value and moved into
  place (`explicit Foo(std::string name) : name_{std::move(name)} {}`). Leave such
  parameters non-`const`: moving from a `const` object silently copies it.

## 4. Immutability, Initialization & Compile-Time First

- Mark locals, reference parameters, and methods `const` by default. Leave
  by-value sink parameters, and locals that are later moved from or returned,
  non-`const`: moving from a `const` object silently copies it.
- Always initialize variables at declaration (`std::size_t count{};`,
  `std::array<std::byte, 64> buf{};`). Pair with GCC's
  `-ftrivial-auto-var-init=pattern` (debug) / `=zero` (release), so that a missed
  one reads a predictable value.
- Use immediately invoked lambdas (IILE) to initialize complex `const` locals
  without leaving them mutable:

```cpp
const auto normalized = [&]() {
  std::string out{raw_input};
  // mutate locally inside IILE
  return out;
}();
```

- Prefer `constexpr` for pure functions and data, and `consteval` for values
  that *must* be validated at compile time (e.g., compile-time format/route
  parsers or lookup tables).
- Mark single-argument constructors and conversion operators `explicit`.
- Prefer strong wrapper structs (`struct UserId { std::uint64_t value; };`)
  over raw primitives to prevent argument-swapping bugs.

## 5. Containers & Bounds Safety

- Replace C arrays `T buf[N]` with `std::array<T, N>`.
- Replace dynamic raw allocations with `std::vector<T>`.
- In C++26, prefer `std::inplace_vector<T, MaxN>` when you want a dynamically
  sized buffer with fixed stack capacity and zero heap allocation (ideal for
  `noexcept` / allocation-free paths).
- Prefer range-based `for` loops and `<ranges>` algorithms over manual index
  arithmetic.
- Rely on `-D_GLIBCXX_ASSERTIONS` so `operator[]` and `std::span` subviews are
  bounds-checked at runtime, and use `.at()` or explicit bounds checks returning
  `std::optional`/`std::expected` whenever an out-of-bounds index is a
  recoverable input error.

## 6. Composition, Sum Types & Concepts Over Inheritance

### Closed Type Sets: `std::variant` + Exhaustive `std::visit`

Replace inheritance hierarchies and untagged `union`s with `std::variant` and an
`overloaded` visitor so the compiler enforces exhaustive handling (like Rust's
`match`):

```cpp
#include <cstdint>
#include <string_view>
#include <variant>

template <class... Ts>
struct overloaded : Ts... {
  using Ts::operator()...;
};

struct Connected { std::uint32_t session_id; };
struct Disconnected { ConfigError reason; };
struct Connecting {};

using LinkState = std::variant<Connecting, Connected, Disconnected>;

// Not noexcept: std::visit throws if an assignment that threw left the variant valueless.
[[nodiscard]] constexpr auto describe(const LinkState& state) -> std::string_view {
  return std::visit(
      overloaded{
          [](const Connecting&) noexcept -> std::string_view { return "connecting"; },
          [](const Connected&) noexcept -> std::string_view { return "connected"; },
          [](const Disconnected&) noexcept -> std::string_view { return "disconnected"; },
      },
      state);
}
```

### Closed Enums: Exhaustive `switch` with `-Wswitch-enum`

For closed `enum class` types, omit catch-all `default:` branches so GCC with
`-Wswitch-enum -Werror` fails the build whenever a new enumerator is added and
unhandled. After the `switch`, call `std::abort()`, never `std::unreachable()`: an
enum can hold a value that is none of its enumerators, and `std::unreachable()`
makes that undefined behavior:

```cpp
#include <cstdlib>

[[nodiscard]] constexpr auto to_string(ConfigError err) noexcept -> std::string_view {
  switch (err) {
    case ConfigError::EmptyHost: return "empty host";
    case ConfigError::InvalidPort: return "invalid port";
  }
  std::abort();  // Not an enumerator: stop, rather than run into undefined behavior.
}
```

Convert an integer from outside (a file, the network, a C API) to an enum only
through a checked function, never a bare `static_cast`. This `switch` is over an
integer, so it needs its `default:`:

```cpp
#include <optional>
#include <utility>

[[nodiscard]] constexpr auto to_config_error(std::uint8_t raw) noexcept
    -> std::optional<ConfigError> {
  switch (raw) {
    case std::to_underlying(ConfigError::EmptyHost): return ConfigError::EmptyHost;
    case std::to_underlying(ConfigError::InvalidPort): return ConfigError::InvalidPort;
    default: return std::nullopt;
  }
}
```

### Static Polymorphism: `concepts`

Prefer `concepts` (like Rust traits) over virtual dispatch when types are known
at compile time:

```cpp
template <typename T>
concept ByteSink = requires(T& sink, std::span<const std::byte> data) {
  { sink.write(data) } -> std::same_as<std::expected<std::size_t, IoError>>;
};
```

### Open Runtime Polymorphism (Only When Necessary)

If dynamic plugin/runtime dispatch is truly required:
- Keep the hierarchy 1 level deep: a pure-virtual interface (`struct ITransport`)
  with `virtual ~ITransport() = default;` and deleted copy/move on the base to
  prevent object slicing.
- Mark concrete implementations `final`.
- Hold instances via `std::unique_ptr<ITransport>`, never raw `ITransport*`.

## 7. Soft-Ban Exception Boundary Pattern

Project code must not `throw`, and functions that cannot fail via STL
allocation should be marked `noexcept`. When calling a throwing STL or
third-party function at a boundary, translate exceptions immediately into
`std::expected`. The function isn't `noexcept`, since copying the message can
itself run out of memory:

```cpp
#include <concepts>
#include <exception>
#include <expected>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

template <std::invocable Fn>
[[nodiscard]] auto catch_to_expected(Fn&& fn)
    -> std::expected<std::invoke_result_t<Fn>, std::string> {
  try {
    if constexpr (std::is_void_v<std::invoke_result_t<Fn>>) {
      std::invoke(std::forward<Fn>(fn));
      return {};
    } else {
      return std::invoke(std::forward<Fn>(fn));
    }
  } catch (const std::exception& ex) {
    return std::unexpected{std::string{ex.what()}};
  } catch (...) {
    return std::unexpected{std::string{"unknown exception"}};
  }
}
```

## 8. Rust-Like Concurrency (`Guarded<T>` & `std::jthread`)

- Prefer `std::jthread` + `std::stop_token` over raw `std::thread` so threads
  join automatically on scope exit (RAII, no `std::terminate` on forgotten
  `join()`).
- Never put a `std::mutex` as a sibling field next to unprotected data. Bundle
  the mutex and its data into an owning wrapper (analogous to Rust's `Mutex<T>`)
  so accessing the value without holding the lock is a compile error. The
  `static_assert` stops a callback from returning a pointer or view that would
  outlive the lock. It can't see one stored in a captured variable or wrapped in
  another type, so never let the reference escape the callback either way:

```cpp
#include <concepts>
#include <functional>
#include <mutex>
#include <ranges>
#include <type_traits>
#include <utility>

template <typename R>
concept escapes_borrow = std::is_reference_v<R> || std::is_pointer_v<std::remove_cvref_t<R>> ||
                         std::ranges::view<std::remove_cvref_t<R>>;

// Rule of Zero: the mutex already makes it neither copyable nor movable.
template <typename T>
class Guarded final {
public:
  // Parentheses, not braces: Guarded<std::vector<int>>(3, 7) holds three 7s, like make_unique.
  template <typename... Args>
    requires std::constructible_from<T, Args...>
  explicit Guarded(Args&&... args) : value_(std::forward<Args>(args)...) {}

  template <std::invocable<T&> Fn>
  auto with_lock(Fn&& fn) {
    static_assert(!escapes_borrow<std::invoke_result_t<Fn, T&>>,
                  "with_lock must not return a pointer, reference or view into the guarded value");
    const std::scoped_lock lock{mutex_};
    return std::invoke(std::forward<Fn>(fn), value_);
  }

  template <std::invocable<const T&> Fn>
  auto with_lock(Fn&& fn) const {
    static_assert(!escapes_borrow<std::invoke_result_t<Fn, const T&>>,
                  "with_lock must not return a pointer, reference or view into the guarded value");
    const std::scoped_lock lock{mutex_};
    return std::invoke(std::forward<Fn>(fn), value_);
  }

private:
  mutable std::mutex mutex_;
  T value_;
};
```

## 9. Safe Integer Arithmetic, Formatting & Binary Parsing

### C++26 Saturation Arithmetic & Safe Integer Comparisons

Signed integer overflow is undefined behavior in C++, and implicit narrowing or
signed/unsigned mismatches cause silent truncation bugs. When computing sizes,
offsets, or untrusted counts, use C++26 `<numeric>` saturation operations and
`<utility>` safe comparisons. These functions were renamed late in C++26
(`std::mul_sat` became `std::saturating_mul`), so older libraries have only the
old names:

```cpp
#include <cstdint>
#include <expected>
#include <numeric>
#include <utility>
#include <version>

[[nodiscard]] constexpr auto safe_total_bytes(std::uint32_t count,
                                              std::uint32_t stride) noexcept
    -> std::uint32_t {
#if __cpp_lib_saturation_arithmetic >= 202603L
  return std::saturating_mul(count, stride);
#else
  return std::mul_sat(count, stride);  // the name before the C++26 rename (P4052)
#endif
}

[[nodiscard]] constexpr auto to_port(int raw_port) noexcept
    -> std::expected<std::uint16_t, ConfigError> {
  if (!std::in_range<std::uint16_t>(raw_port) || raw_port == 0) {
    return std::unexpected{ConfigError::InvalidPort};
  }
  return static_cast<std::uint16_t>(raw_port);
}
```

A saturated size is bounded but wrong, so reject it where the exact value matters.

Also prefer `std::saturating_add`, `std::saturating_sub`, `std::saturating_div`,
`std::saturating_cast<To>(x)`, and `std::cmp_less` / `std::cmp_equal` over raw
casts or ad-hoc overflow checks.

### Type-Safe Formatting & Output (`<print>` / `<format>`)

Never use `printf`, `sprintf`, `snprintf`, or stateful `<iostream>`
manipulators (`std::hex`, `std::setw`). Use compile-time-checked `<format>`
and `<print>`:

```cpp
#include <format>
#include <print>

void log_endpoint(std::string_view host, std::uint16_t port) {
  std::println("connecting to {}:{}", host, port);
}
```

### Strict-Aliasing-Safe Binary Parsing (`std::bit_cast` & `std::as_bytes`)

Never use `reinterpret_cast` or `union` type-punning to serialize or parse
binary data. Copy exact byte slices via `std::as_bytes` / `std::as_writable_bytes`
and convert trivially copyable values with `std::bit_cast`:

```cpp
#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

[[nodiscard]] constexpr auto read_u32_le(std::span<const std::byte> bytes) noexcept
    -> std::expected<std::uint32_t, ParseError> {
  if (bytes.size() < sizeof(std::uint32_t)) {
    return std::unexpected{ParseError::Truncated};
  }
  std::array<std::byte, sizeof(std::uint32_t)> raw{};
  std::ranges::copy(bytes.first<sizeof(std::uint32_t)>(), raw.begin());
  const auto val = std::bit_cast<std::uint32_t>(raw);
  if constexpr (std::endian::native == std::endian::big) {
    return std::byteswap(val);
  } else {
    return val;
  }
}
```
