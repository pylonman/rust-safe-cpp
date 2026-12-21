# Safe C/C++ Library FFI Wrappers

Raw pointers are permitted **only** inside dedicated boundary modules that
interface with C or legacy C++ libraries (analogous to Rust's `unsafe` FFI
wrapper modules). Application and domain logic must never see raw handles,
nullable pointers, or C error codes.

## Boundary Design Rules

1. **Quarantine Raw Pointers**: Put all C/legacy-C++ interop in a dedicated
   namespace/module (e.g., `src/ffi/`). Public headers of that module expose
   only safe RAII types, `std::span`, `std::string_view`, `std::optional`, and
   `std::expected`.
2. **Immediate Ownership Transfer**: Wrap every returned C handle on the very
   next line in a `std::unique_ptr<Handle, StatelessDeleter>` (zero runtime
   size overhead compared to a raw pointer). Never store raw owning pointers
   across multiple statements.
3. **Zero-Null Guarantee Outside FFI**: Check every pointer returned by a C
   library for `nullptr` inside the boundary and convert failures into
   `std::expected<SafeType, FfiError>`.
4. **Document Soundness**: Every pointer dereference, `std::span` construction
   from `(ptr, len)`, or `reinterpret_cast` required by a C API must carry a
   `// SAFETY: ...` comment stating why the preconditions hold (matching Rust's
   `// SAFETY:` discipline).
5. **Isolate Third-Party Warnings**: Include third-party C/C++ headers as
   system headers (`is_system: true` in Meson) so strict project flags remain
   uncompromised.

## Pattern 1: Wrapping an Opaque C Handle with `std::unique_ptr`

Using a stateless deleter struct gives Rule of Zero on the wrapper class and
zero memory overhead (`sizeof(UniqueHandle) == sizeof(void*)`):

```cpp
#include <cerrno>
#include <cstdio>
#include <expected>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

struct FileCloser {
  void operator()(std::FILE* file) const noexcept {
    // SAFETY: unique_ptr owns the handle, and never calls its deleter with a null pointer.
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory)
    std::fclose(file);
  }
};

// ISO C doesn't promise that a failed call sets errno, and errc{} would mean "no error".
[[nodiscard]] inline auto last_errc() noexcept -> std::errc {
  return errno == 0 ? std::errc::io_error : static_cast<std::errc>(errno);
}

class SafeFile final {
public:
  // Take const std::string& (or a dedicated NUL-terminated view), NOT std::string_view,
  // because std::fopen requires a NUL-terminated C string.
  [[nodiscard]] static auto open(const std::string& path, const std::string& mode) noexcept
      -> std::expected<SafeFile, std::errc> {
    errno = 0;
    // SAFETY: std::string::c_str() is guaranteed NUL-terminated for the duration of the call.
    UniqueFile handle{std::fopen(path.c_str(), mode.c_str())};
    if (!handle) {
      return std::unexpected{last_errc()};
    }
    return SafeFile{std::move(handle)};
  }

  // Call this after writing: a failed flush is only reported here. The destructor is the
  // fallback, and has to ignore the error.
  [[nodiscard]] auto close() noexcept -> std::expected<void, std::errc> {
    if (!handle_) {
      return {};
    }
    errno = 0;
    // SAFETY: release() gives up ownership, so the handle is closed exactly once.
    if (std::fclose(handle_.release()) != 0) {
      return std::unexpected{last_errc()};
    }
    return {};
  }

  // Rule of Zero: move-only inherited automatically from std::unique_ptr!

private:
  using UniqueFile = std::unique_ptr<std::FILE, FileCloser>;

  explicit SafeFile(UniqueFile handle) noexcept : handle_{std::move(handle)} {}

  UniqueFile handle_;
};
```

## Pattern 2: Safe Buffer Bridging (`std::span` <-> `(T*, size_t)`)

Never pass raw pointer + length pairs through application APIs. Convert at the
exact C call site:

```cpp
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>

// Calling a C function: int c_write(C_Ctx* ctx, const void* buf, size_t len);
[[nodiscard]] auto write_bytes(C_Ctx& ctx, std::span<const std::byte> data) noexcept
    -> std::expected<std::size_t, IoError> {
  if (data.empty()) {
    return std::size_t{0};
  }
  // SAFETY: data.data() is non-null when !data.empty(), and data.size_bytes()
  // accurately bounds the readable byte range.
  const int rc = c_write(&ctx, data.data(), data.size_bytes());
  if (rc < 0) {
    return std::unexpected{map_c_error(rc)};
  }
  return static_cast<std::size_t>(rc);
}

// Receiving a buffer from C: const uint8_t* ptr; size_t len;
[[nodiscard]] auto view_c_buffer(const std::uint8_t* ptr, std::size_t len) noexcept
    -> std::expected<std::span<const std::byte>, FfiError> {
  if (ptr == nullptr && len > 0U) {
    return std::unexpected{FfiError::NullPointerWithNonZeroLength};
  }
  if (len == 0U) {
    return std::span<const std::byte>{};
  }
  // SAFETY: Caller / C library guarantees [ptr, ptr + len) is valid and immutable
  // for the lifetime of the returned span.
  return std::as_bytes(std::span{ptr, len});
}
```

## Pattern 3: NUL-Terminated Strings at C Boundaries

`std::string_view` is **not** guaranteed to be NUL-terminated. Passing
`sv.data()` to a C function expecting `const char*` is a classic out-of-bounds
read bug.

- Accept `const std::string&` at C boundary functions when NUL-termination is
  required, **or**
- Accept a lightweight `ZStringView` wrapper that can only be constructed from
  string literals or `const std::string&` (never arbitrary `std::string_view`).
- When receiving a `const char*` from C, check `nullptr` first and copy into
  `std::string` (or return `std::string_view` only if the C library guarantees
  static or parent-bound lifetime).

## Pattern 4: Wrapping Legacy Throwing C++ Libraries

When wrapping a third-party C++ library that throws exceptions or returns raw
pointers:
- Catch `const std::exception&` and `...` inside the boundary wrapper and
  return `std::expected<T, AdapterError>`.
- Never let third-party exceptions escape into `noexcept` domain code.
- Immediately transfer ownership of any factory-returned raw pointers into
  `std::unique_ptr` before performing any operation that could fail.
