#pragma once

#include <cstdint>
#include <cstdlib>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

enum class ConfigError : std::uint8_t {
  EmptyHost,
  InvalidPort,
};

[[nodiscard]] constexpr auto to_string(ConfigError err) noexcept -> std::string_view {
  switch (err) {
    case ConfigError::EmptyHost: return "empty host";
    case ConfigError::InvalidPort: return "invalid port";
  }
  std::abort();  // Not an enumerator: stop, rather than run into undefined behavior.
}

[[nodiscard]] constexpr auto to_config_error(std::uint8_t raw) noexcept
    -> std::optional<ConfigError> {
  switch (raw) {
    case std::to_underlying(ConfigError::EmptyHost): return ConfigError::EmptyHost;
    case std::to_underlying(ConfigError::InvalidPort): return ConfigError::InvalidPort;
    default: return std::nullopt;
  }
}

[[nodiscard]] constexpr auto to_port(int raw_port) noexcept
    -> std::expected<std::uint16_t, ConfigError> {
  if (!std::in_range<std::uint16_t>(raw_port) || raw_port == 0) {
    return std::unexpected{ConfigError::InvalidPort};
  }
  return static_cast<std::uint16_t>(raw_port);
}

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
