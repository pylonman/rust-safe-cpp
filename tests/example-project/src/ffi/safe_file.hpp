#pragma once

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
