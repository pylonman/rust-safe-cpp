#pragma once

#include "endpoint.hpp"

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
