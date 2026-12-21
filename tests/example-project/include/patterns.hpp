#pragma once

#include <cstddef>
#include <expected>
#include <string>
#include <string_view>

[[nodiscard]] auto endpoint_label(std::string_view host, int raw_port) -> std::string;
[[nodiscard]] auto parse_int(const std::string& text) -> std::expected<int, std::string>;
[[nodiscard]] auto link_label(bool is_up) -> std::string_view;
[[nodiscard]] auto guarded_count(std::size_t count, int value) -> std::size_t;
