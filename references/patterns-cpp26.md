# C++26 Safe Idioms, Ownership & Lifetime Patterns

Concrete C++26 patterns that replicate Rust's safety guarantees while keeping
code idiomatic and zero-overhead.

## 1. Result-Pattern Construction (`std::expected` + No Zombie Objects)

Never expose a throwing constructor or a two-phase `init()` method that leaves
objects in a half-constructed state. Gate construction behind a private
constructor (or private passkey tag) and validate invariants in a `create()`
factory returning `std::expected<T, Error>`.

```cpp
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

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
class** that owns a single raw OS/C resource, and make it **move-only** (using
C++26 `= delete("reason")` for clear diagnostics):

```cpp
class FileDescriptor final {
public:
  FileDescriptor(const FileDescriptor&) = delete("FileDescriptor has unique ownership");
  auto operator=(const FileDescriptor&) -> FileDescriptor& = delete("FileDescriptor has unique ownership");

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
  place (`explicit Foo(std::string name) : name_{std::move(name)} {}`).

## 4. Immutability, Initialization & Compile-Time First

- Mark locals, parameters, and methods `const` by default.
- Always initialize variables at declaration (`std::size_t count{};`,
  `std::array<std::byte, 64> buf{};`). Pair with GCC's
  `-ftrivial-auto-var-init=pattern` (debug) / `=zero` (release) to eliminate
  uninitialized stack reads.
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
#include <variant>

template <class... Ts>
struct overloaded : Ts... {
  using Ts::operator()...;
};

struct Connected { std::uint32_t session_id; };
struct Disconnected { ConfigError reason; };
struct Connecting {};

using LinkState = std::variant<Connecting, Connected, Disconnected>;

[[nodiscard]] constexpr auto describe(const LinkState& state) noexcept -> std::string_view {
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
unhandled:

```cpp
[[nodiscard]] constexpr auto to_string(ConfigError err) noexcept -> std::string_view {
  switch (err) {
    case ConfigError::EmptyHost: return "empty host";
    case ConfigError::InvalidPort: return "invalid port";
  }
  std::unreachable();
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
`std::expected`:

```cpp
#include <exception>
#include <expected>
#include <string>

template <typename Fn>
[[nodiscard]] auto catch_to_expected(Fn&& fn) noexcept
    -> std::expected<std::invoke_result_t<Fn>, std::string> {
  try {
    return std::forward<Fn>(fn)();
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
  so accessing the value without holding the lock is a compile error:

```cpp
#include <mutex>
#include <utility>

template <typename T>
class Guarded final {
public:
  template <typename... Args>
  explicit Guarded(Args&&... args) : value_{std::forward<Args>(args)...} {}

  Guarded(const Guarded&) = delete("Guarded is not copyable");
  auto operator=(const Guarded&) -> Guarded& = delete("Guarded is not copyable");

  template <typename Fn>
  auto with_lock(Fn&& fn) {
    std::scoped_lock lock{mutex_};
    return std::forward<Fn>(fn)(value_);
  }

  template <typename Fn>
  auto with_lock(Fn&& fn) const {
    std::scoped_lock lock{mutex_};
    return std::forward<Fn>(fn)(value_);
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
`<utility>` safe comparisons:

```cpp
#include <cstdint>
#include <numeric>
#include <utility>

[[nodiscard]] constexpr auto safe_total_bytes(std::uint32_t count,
                                              std::uint32_t stride) noexcept
    -> std::uint32_t {
  return std::mul_sat(count, stride);
}

[[nodiscard]] constexpr auto to_port(int raw_port) noexcept
    -> std::expected<std::uint16_t, ConfigError> {
  if (!std::in_range<std::uint16_t>(raw_port) || raw_port == 0) {
    return std::unexpected{ConfigError::InvalidPort};
  }
  return static_cast<std::uint16_t>(raw_port);
}
```

Also prefer `std::add_sat`, `std::sub_sat`, `std::div_sat`,
`std::saturate_cast<To>(x)`, and `std::cmp_less` / `std::cmp_equal` over raw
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
  for (std::size_t i = 0; i < raw.size(); ++i) {
    raw[i] = bytes[i];
  }
  const auto val = std::bit_cast<std::uint32_t>(raw);
  if constexpr (std::endian::native == std::endian::big) {
    return std::byteswap(val);
  }
  return val;
}
```
