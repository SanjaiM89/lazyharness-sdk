#pragma once

#include <optional>
#include <utility>

namespace lazycode::util {

template <class T>
class Lazy {
 public:
  explicit Lazy(std::function<T()> fn) : fn_(std::move(fn)) {}

  const T &operator()() const {
    if (!loaded_) {
      loaded_ = true;
      value_.emplace(fn_());
    }
    return *value_;
  }

 private:
  std::function<T()> fn_;
  mutable bool loaded_ = false;
  mutable std::optional<T> value_;
};

template <class F>
auto lazy(F fn) {
  using T = std::invoke_result_t<F &>;
  return Lazy<T>(std::move(fn));
}

}  // namespace lazycode::util
