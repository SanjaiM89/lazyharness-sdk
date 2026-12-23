#pragma once

#include <asio.hpp>

#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "util/result.hpp"

namespace lazycode::util {

// The error channel retry operates on: a message, an optional machine code,
// and an optional cause chain, mirroring the JS Error shape the upstream
// transient check inspects.
struct RetryError {
  std::string message;
  std::string code;
  std::shared_ptr<const RetryError> cause;

  bool operator==(const RetryError &) const = default;
};

bool isTransientError(const RetryError &error);

struct RetryOptions {
  int64_t attempts = 3;
  int64_t delayMs = 500;
  double factor = 2;
  int64_t maxDelayMs = 10000;
  // Empty means isTransientError.
  std::function<bool(const RetryError &)> retryIf;
};

// Calls `operation` until it succeeds, the attempt budget is spent, or the
// error is not retryable, sleeping min(delay * factor^attempt, maxDelay)
// between attempts. `operation` returns awaitable<Result<T, RetryError>>.
template <class T, class Operation>
asio::awaitable<Result<T, RetryError>> retry(Operation operation, RetryOptions options = {}) {
  const auto retryIf = options.retryIf ? std::function<bool(const RetryError &)>(options.retryIf)
                                       : std::function<bool(const RetryError &)>(isTransientError);
  RetryError lastError;
  for (int64_t attempt = 0; attempt < options.attempts; ++attempt) {
    auto result = co_await operation();
    if (result.hasValue()) co_return result;
    lastError = result.error();
    if (attempt == options.attempts - 1 || !retryIf(lastError)) co_return Result<T, RetryError>::err(std::move(lastError));
    const double grown = static_cast<double>(options.delayMs) * std::pow(options.factor, static_cast<double>(attempt));
    const int64_t waitMs =
        grown >= static_cast<double>(options.maxDelayMs) ? options.maxDelayMs : static_cast<int64_t>(grown);
    if (waitMs > 0) {
      asio::steady_timer timer(co_await asio::this_coro::executor);
      timer.expires_after(std::chrono::milliseconds(waitMs));
      co_await timer.async_wait(asio::use_awaitable);
    }
  }
  co_return Result<T, RetryError>::err(std::move(lastError));
}

}  // namespace lazycode::util
