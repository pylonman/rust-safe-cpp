#include "core.hpp"

#include "ffi/safe_file.hpp"
#include "parse.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <system_error>

auto block_size(std::span<const std::byte> header) noexcept
    -> std::expected<std::uint32_t, std::errc> {
  constexpr std::size_t field = sizeof(std::uint32_t);
  if (header.size() < 2 * field) {
    return std::unexpected{std::errc::message_size};
  }
  const auto count = read_u32_le(header.first<field>());
  const auto stride = read_u32_le(header.subspan<field, field>());
  if (!count || !stride) {
    return std::unexpected{std::errc::message_size};
  }
  return safe_total_bytes(*count, *stride);
}

auto create_empty_file(const std::string& path) noexcept -> std::expected<void, std::errc> {
  return SafeFile::open(path, "w").and_then([](SafeFile file) { return file.close(); });
}
