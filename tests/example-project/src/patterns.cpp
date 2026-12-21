// Instantiates the header-only patterns, so that the gate compiles and analyzes them.
#include "patterns.hpp"

#include "catch_to_expected.hpp"
#include "endpoint.hpp"
#include "guarded.hpp"
#include "link_state.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>
#include <vector>

auto endpoint_label(std::string_view host, int raw_port) -> std::string {
  return to_port(raw_port)
      .and_then([host](auto port) { return Endpoint::create(host, port); })
      .transform([](const Endpoint& endpoint) { return std::string{endpoint.host()}; })
      .value_or("invalid");
}

auto parse_int(const std::string& text) -> std::expected<int, std::string> {
  return catch_to_expected([&text] { return std::stoi(text); });
}

auto link_label(bool is_up) -> std::string_view {
  return describe(is_up ? LinkState{Connected{.session_id = 1U}}
                        : LinkState{Disconnected{.reason = ConfigError::EmptyHost}});
}

auto guarded_count(std::size_t count, int value) -> std::size_t {
  const Guarded<std::vector<int>> guarded(count, value);
  return guarded.with_lock([](const std::vector<int>& items) { return items.size(); });
}
