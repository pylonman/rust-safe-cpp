#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numeric>
#include <span>
#include <version>

enum class ParseError : std::uint8_t { Truncated };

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

[[nodiscard]] constexpr auto safe_total_bytes(std::uint32_t count,
                                              std::uint32_t stride) noexcept
    -> std::uint32_t {
#if __cpp_lib_saturation_arithmetic >= 202603L
  return std::saturating_mul(count, stride);
#else
  return std::mul_sat(count, stride);  // the name before the C++26 rename (P4052)
#endif
}
