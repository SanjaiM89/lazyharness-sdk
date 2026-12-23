#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>

#include "util/retry.hpp"

using namespace lazycode::util;

namespace {

template <class T>
T runSync(std::function<asio::awaitable<T>()> operation) {
  asio::io_context io;
  std::optional<T> result;
  std::exception_ptr failure;
  asio::co_spawn(
      io,
      [&]() -> asio::awaitable<void> {
        try {
          result = co_await operation();
        } catch (...) {
          failure = std::current_exception();
        }
      },
      asio::detached);
  io.run();
  if (failure) std::rethrow_exception(failure);
  return *result;
}

using ErrorResult = lazycode::Result<std::string, RetryError>;

asio::awaitable<ErrorResult> succeed(std::string value) { co_return ErrorResult::ok(std::move(value)); }

asio::awaitable<ErrorResult> failWith(RetryError error) { co_return ErrorResult::err(std::move(error)); }

}  // namespace

TEST_CASE("retries transient failures up to the configured attempt count", "[retry]") {
  int attempts = 0;
  const auto retried = runSync<ErrorResult>([&]() -> asio::awaitable<ErrorResult> {
    co_return co_await retry<std::string>(
        [&]() -> asio::awaitable<ErrorResult> {
          ++attempts;
          if (attempts < 3) co_return co_await failWith(RetryError{"Failed to fetch"});
          co_return co_await succeed("ready");
        },
        RetryOptions{.delayMs = 0});
  });
  REQUIRE(retried.hasValue());
  REQUIRE(retried.value() == "ready");
  REQUIRE(attempts == 3);
}

TEST_CASE("retries a transient failure wrapped as the cause of a transport error", "[retry]") {
  std::vector<RetryError> failures;
  const auto result = runSync<ErrorResult>([&]() -> asio::awaitable<ErrorResult> {
    co_return co_await retry<std::string>(
        [&]() -> asio::awaitable<ErrorResult> {
          const RetryError cause{"Failed to fetch"};
          failures.push_back(cause);
          co_return ErrorResult::err(
              RetryError{.message = "Transport", .cause = std::make_shared<const RetryError>(cause)});
        },
        RetryOptions{.delayMs = 0});
  });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().message == "Transport");
  REQUIRE(failures.size() == 3);
  REQUIRE(isTransientError(result.error()));
}

TEST_CASE("does not retry a transport error whose cause is not transient", "[retry]") {
  int attempts = 0;
  const auto result = runSync<ErrorResult>([&]() -> asio::awaitable<ErrorResult> {
    co_return co_await retry<std::string>(
        [&]() -> asio::awaitable<ErrorResult> {
          ++attempts;
          co_return ErrorResult::err(RetryError{.message = "Transport",
                                                  .cause = std::make_shared<const RetryError>(RetryError{"invalid response"})});
        },
        RetryOptions{.delayMs = 0});
  });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().message == "Transport");
  REQUIRE(attempts == 1);
}

TEST_CASE("does not retry other failures", "[retry]") {
  int attempts = 0;
  const auto result = runSync<ErrorResult>([&]() -> asio::awaitable<ErrorResult> {
    co_return co_await retry<std::string>(
        [&]() -> asio::awaitable<ErrorResult> {
          ++attempts;
          co_return co_await failWith(RetryError{"invalid response"});
        },
        RetryOptions{.delayMs = 0});
  });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().message == "invalid response");
  REQUIRE(attempts == 1);
}

TEST_CASE("uses a caller-owned retry condition", "[retry]") {
  int attempts = 0;
  const auto result = runSync<ErrorResult>([&]() -> asio::awaitable<ErrorResult> {
    co_return co_await retry<std::string>(
        [&]() -> asio::awaitable<ErrorResult> {
          ++attempts;
          co_return co_await failWith(RetryError{"retry me"});
        },
        RetryOptions{.attempts = 2, .delayMs = 0, .retryIf = [](const RetryError &) { return true; }});
  });
  REQUIRE_FALSE(result.hasValue());
  REQUIRE(result.error().message == "retry me");
  REQUIRE(attempts == 2);
}
