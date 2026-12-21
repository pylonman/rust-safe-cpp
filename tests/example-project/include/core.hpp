#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <system_error>

// The size of a record block: a little-endian count and stride at the start of `header`.
[[nodiscard]] auto block_size(std::span<const std::byte> header) noexcept
    -> std::expected<std::uint32_t, std::errc>;

[[nodiscard]] auto create_empty_file(const std::string& path) noexcept
    -> std::expected<void, std::errc>;
