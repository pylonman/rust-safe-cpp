#pragma once

#include <concepts>
#include <exception>
#include <expected>
#include <functional>
#include <string>
#include <type_traits>
#include <utility>

template <std::invocable Fn>
[[nodiscard]] auto catch_to_expected(Fn&& fn)
    -> std::expected<std::invoke_result_t<Fn>, std::string> {
  try {
    if constexpr (std::is_void_v<std::invoke_result_t<Fn>>) {
      std::invoke(std::forward<Fn>(fn));
      return {};
    } else {
      return std::invoke(std::forward<Fn>(fn));
    }
  } catch (const std::exception& ex) {
    return std::unexpected{std::string{ex.what()}};
  } catch (...) {
    return std::unexpected{std::string{"unknown exception"}};
  }
}
