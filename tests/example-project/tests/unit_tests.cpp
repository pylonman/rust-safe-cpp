#include "catch_to_expected.hpp"
#include "core.hpp"
#include "endpoint.hpp"
#include "guarded.hpp"
#include "patterns.hpp"

#include <array>
#include <cstddef>
#include <print>
#include <source_location>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

int failures = 0;

void check(bool passed, std::source_location where = std::source_location::current()) {
  if (!passed) {
    std::println("FAILED: {}:{}", where.file_name(), where.line());
    ++failures;
  }
}

}  // namespace

int main() {
  constexpr std::array header{std::byte{3}, std::byte{0}, std::byte{0}, std::byte{0},
                              std::byte{0}, std::byte{1}, std::byte{0}, std::byte{0}};
  check(block_size(header) == 768U);
  check(!block_size(std::span{header}.first(7)));

  check(endpoint_label("localhost", 80) == "localhost");
  check(endpoint_label("localhost", 70000) == "invalid");
  check(endpoint_label("", 80) == "invalid");
  check(to_config_error(1) == ConfigError::InvalidPort);
  check(!to_config_error(7));

  check(parse_int("42") == 42);
  check(!parse_int("forty-two"));
  check(catch_to_expected([] {}).has_value());
  check(!catch_to_expected([] { throw std::runtime_error{"boom"}; }));

  check(link_label(true) == "connected");
  check(guarded_count(3, 7) == 3U);

  Guarded<int> counter(0);
  {
    std::vector<std::jthread> threads;
    for (int i = 0; i < 4; ++i) {
      threads.emplace_back([&counter] {
        for (int j = 0; j < 1000; ++j) {
          counter.with_lock([](int& value) { ++value; });
        }
      });
    }
  }
  check(counter.with_lock([](const int& value) { return value; }) == 4000);

  check(!create_empty_file("/nonexistent-directory/file"));
  return failures == 0 ? 0 : 1;
}
