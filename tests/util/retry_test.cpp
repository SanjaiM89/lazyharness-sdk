#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>
#include <asio/ip/tcp.hpp>

#include <algorithm>
#include <array>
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

TEST_CASE("retries a real network failure wrapped as the cause of a transport error", "[retry]") {
  asio::io_context io;
  asio::ip::tcp::acceptor acceptor(io, asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), 0));
  const auto port = acceptor.local_endpoint().port();
  std::vector<RetryError> failures;
  std::optional<ErrorResult> result;

  asio::co_spawn(
      io,
      [&]() -> asio::awaitable<void> {
        for (int attempt = 0; attempt < 3; ++attempt) {
          asio::ip::tcp::socket server = co_await acceptor.async_accept(asio::use_awaitable);
          std::array<char, 1024> request{};
          asio::error_code readError;
          co_await server.async_read_some(asio::buffer(request),
                                          asio::redirect_error(asio::use_awaitable, readError));
          server.set_option(asio::socket_base::linger(true, 0));
          server.close();
        }
      },
      asio::detached);

  asio::co_spawn(
      io,
      [&]() -> asio::awaitable<void> {
        result = co_await retry<std::string>(
            [&]() -> asio::awaitable<ErrorResult> {
              asio::ip::tcp::socket socket(io);
              co_await socket.async_connect(asio::ip::tcp::endpoint(asio::ip::make_address("127.0.0.1"), port),
                                            asio::use_awaitable);
              co_await asio::async_write(socket, asio::buffer(std::string("GET /api/project HTTP/1.1\r\n\r\n")),
                                         asio::use_awaitable);
              std::array<char, 64> response{};
              asio::error_code error;
              co_await socket.async_read_some(asio::buffer(response), asio::redirect_error(asio::use_awaitable, error));
              if (!error) {
                co_await socket.async_read_some(asio::buffer(response),
                                                asio::redirect_error(asio::use_awaitable, error));
              }
              RetryError cause;
              cause.message = error.message();
              if (error == asio::error::connection_reset) cause.code = "ECONNRESET";
              else if (error == asio::error::connection_refused) cause.code = "ECONNREFUSED";
              else if (error == asio::error::broken_pipe) cause.code = "EPIPE";
              else if (error == asio::error::timed_out) cause.code = "ETIMEDOUT";
              failures.push_back(cause);
              co_return ErrorResult::err(
                  RetryError{.message = "Transport", .cause = std::make_shared<const RetryError>(cause)});
            },
            RetryOptions{.delayMs = 0});
        io.stop();
      },
      asio::detached);

  io.run();
  REQUIRE(result.has_value());
  REQUIRE_FALSE(result->hasValue());
  REQUIRE(result->error().message == "Transport");
  REQUIRE(failures.size() == 3);
  REQUIRE(std::all_of(failures.begin(), failures.end(), [](const RetryError &cause) {
    return isTransientError(cause);
  }));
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
