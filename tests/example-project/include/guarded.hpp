#pragma once

#include <concepts>
#include <functional>
#include <mutex>
#include <ranges>
#include <type_traits>
#include <utility>

template <typename R>
concept escapes_borrow = std::is_reference_v<R> || std::is_pointer_v<std::remove_cvref_t<R>> ||
                         std::ranges::view<std::remove_cvref_t<R>>;

// Rule of Zero: the mutex already makes it neither copyable nor movable.
template <typename T>
class Guarded final {
public:
  // Parentheses, not braces: Guarded<std::vector<int>>(3, 7) holds three 7s, like make_unique.
  template <typename... Args>
    requires std::constructible_from<T, Args...>
  explicit Guarded(Args&&... args) : value_(std::forward<Args>(args)...) {}

  template <std::invocable<T&> Fn>
  auto with_lock(Fn&& fn) {
    static_assert(!escapes_borrow<std::invoke_result_t<Fn, T&>>,
                  "with_lock must not return a pointer, reference or view into the guarded value");
    const std::scoped_lock lock{mutex_};
    return std::invoke(std::forward<Fn>(fn), value_);
  }

  template <std::invocable<const T&> Fn>
  auto with_lock(Fn&& fn) const {
    static_assert(!escapes_borrow<std::invoke_result_t<Fn, const T&>>,
                  "with_lock must not return a pointer, reference or view into the guarded value");
    const std::scoped_lock lock{mutex_};
    return std::invoke(std::forward<Fn>(fn), value_);
  }

private:
  mutable std::mutex mutex_;
  T value_;
};
