#pragma once

#include <functional>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <variant>

namespace lazycode {

struct BadResultAccess : std::logic_error {
  BadResultAccess() : std::logic_error("bad Result access") {}
};

// Minimal stand-in for std::expected (C++23): either a value T or an error E.
template <class T, class E>
class Result {
 public:
  static Result ok(T value) { return Result(std::in_place_index<0>, std::move(value)); }
  static Result err(E error) { return Result(std::in_place_index<1>, std::move(error)); }

  // A default result is a success holding a default value, like the void
  // specialization: completion machinery such as asio's co_spawn handler
  // storage default-constructs the result type before filling it in.
  Result() requires std::is_default_constructible_v<T> : data_(std::in_place_index<0>) {}

  template <class U = T>
    requires(std::is_constructible_v<T, U &&> && !std::is_same_v<std::remove_cvref_t<U>, Result>)
  Result(U &&value) : data_(std::in_place_index<0>, std::forward<U>(value)) {}

  template <class G = E>
    requires(std::is_constructible_v<E, G &&> && !std::is_convertible_v<G &&, T> &&
             !std::is_same_v<std::remove_cvref_t<G>, Result>)
  Result(G &&error) : data_(std::in_place_index<1>, std::forward<G>(error)) {}

  [[nodiscard]] bool hasValue() const noexcept { return data_.index() == 0; }
  explicit operator bool() const noexcept { return hasValue(); }

  [[nodiscard]] T &value() & {
    if (!hasValue()) throw BadResultAccess();
    return std::get<0>(data_);
  }
  [[nodiscard]] const T &value() const & {
    if (!hasValue()) throw BadResultAccess();
    return std::get<0>(data_);
  }
  [[nodiscard]] T &&value() && {
    if (!hasValue()) throw BadResultAccess();
    return std::get<0>(std::move(data_));
  }

  [[nodiscard]] E &error() & {
    if (hasValue()) throw BadResultAccess();
    return std::get<1>(data_);
  }
  [[nodiscard]] const E &error() const & {
    if (hasValue()) throw BadResultAccess();
    return std::get<1>(data_);
  }
  [[nodiscard]] E &&error() && {
    if (hasValue()) throw BadResultAccess();
    return std::get<1>(std::move(data_));
  }

  [[nodiscard]] T &operator*() & { return value(); }
  [[nodiscard]] const T &operator*() const & { return value(); }
  [[nodiscard]] T &&operator*() && { return std::move(*this).value(); }
  [[nodiscard]] T *operator->() { return &value(); }
  [[nodiscard]] const T *operator->() const { return &value(); }

  template <class F>
  auto map(F &&fn) const & -> Result<std::invoke_result_t<F, const T &>, E> {
    if (hasValue()) return std::invoke(std::forward<F>(fn), std::get<0>(data_));
    return Result<std::invoke_result_t<F, const T &>, E>::err(std::get<1>(data_));
  }

  template <class F>
  auto mapError(F &&fn) const & -> Result<T, std::invoke_result_t<F, const E &>> {
    if (!hasValue()) return Result<T, std::invoke_result_t<F, const E &>>::err(std::invoke(std::forward<F>(fn), std::get<1>(data_)));
    return Result<T, std::invoke_result_t<F, const E &>>::ok(std::get<0>(data_));
  }

 private:
  template <size_t Index, class U>
  Result(std::in_place_index_t<Index> tag, U &&value) : data_(tag, std::forward<U>(value)) {}

  std::variant<T, E> data_;
};

template <class E>
class Result<void, E> {
 public:
  // A default void result is a success, so completion handlers that need one
  // on their exception path can default-construct it.
  Result() : data_(std::in_place_index<0>) {}

  static Result ok() { return Result(std::in_place_index<0>); }
  static Result err(E error) { return Result(std::in_place_index<1>, std::move(error)); }

  template <class G = E>
    requires(std::is_constructible_v<E, G &&>)
  Result(G &&error) : data_(std::in_place_index<1>, std::forward<G>(error)) {}

  [[nodiscard]] bool hasValue() const noexcept { return data_.index() == 0; }
  explicit operator bool() const noexcept { return hasValue(); }

  void value() const {
    if (!hasValue()) throw BadResultAccess();
  }

  [[nodiscard]] E &error() & {
    if (hasValue()) throw BadResultAccess();
    return std::get<1>(data_);
  }
  [[nodiscard]] const E &error() const & {
    if (hasValue()) throw BadResultAccess();
    return std::get<1>(data_);
  }

 private:
  template <size_t Index, class U>
  Result(std::in_place_index_t<Index> tag, U &&value) : data_(tag, std::forward<U>(value)) {}
  explicit Result(std::in_place_index_t<0> tag) : data_(tag) {}

  std::variant<std::monostate, E> data_;
};

}  // namespace lazycode
