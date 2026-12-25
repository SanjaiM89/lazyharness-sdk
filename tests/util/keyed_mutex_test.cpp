#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "util/keyed_mutex.hpp"

using namespace lazycode;
using lazycode::util::keyed_mutex::KeyedMutex;

namespace {

asio::awaitable<void> yieldNow() {
  asio::steady_timer timer(co_await asio::this_coro::executor);
  timer.expires_after(std::chrono::milliseconds(0));
  co_await timer.async_wait(asio::use_awaitable);
}

struct Deferred {
  explicit Deferred(const asio::any_io_executor &executor) : timer(executor) {
    timer.expires_at(asio::steady_timer::time_point::max());
  }

  void succeed() {
    done = true;
    auto *self = this;
    asio::post(timer.get_executor(), [self] { self->timer.cancel(); });
  }

  asio::awaitable<void> await() {
    if (done) co_return;
    std::error_code ignored;
    co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  }

  asio::steady_timer timer;
  bool done = false;
};

using Outcome = Result<void, std::string>;

asio::awaitable<Outcome> noop() { co_return Outcome::ok(); }

}  // namespace

TEST_CASE("serializes effects with the same key", "[keyed-mutex]") {
  asio::io_context context;
  KeyedMutex mutex;
  Deferred firstStarted(context.get_executor());
  Deferred releaseFirst(context.get_executor());
  Deferred secondStarted(context.get_executor());
  Deferred firstDone(context.get_executor());
  Deferred secondDone(context.get_executor());

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        auto outcome = co_await mutex.withLock("shared", [&]() -> asio::awaitable<Outcome> {
          firstStarted.succeed();
          co_await releaseFirst.await();
          co_return Outcome::ok();
        });
        REQUIRE(outcome.hasValue());
        firstDone.succeed();
        co_return;
      },
      asio::detached);

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        co_await firstStarted.await();
        asio::co_spawn(
            context,
            [&]() -> asio::awaitable<void> {
              auto outcome = co_await mutex.withLock("shared", [&]() -> asio::awaitable<Outcome> {
                secondStarted.succeed();
                co_return Outcome::ok();
              });
              REQUIRE(outcome.hasValue());
              secondDone.succeed();
              co_return;
            },
            asio::detached);
        co_await yieldNow();
        REQUIRE_FALSE(secondStarted.done);
        releaseFirst.succeed();
        co_await firstDone.await();
        co_await secondDone.await();
        REQUIRE(mutex.size() == 0);
        co_return;
      },
      asio::detached);

  context.run();
  REQUIRE(firstDone.done);
  REQUIRE(secondDone.done);
}

TEST_CASE("allows different keys to proceed independently", "[keyed-mutex]") {
  asio::io_context context;
  KeyedMutex mutex;
  Deferred firstStarted(context.get_executor());
  Deferred releaseFirst(context.get_executor());
  Deferred firstDone(context.get_executor());
  Deferred secondFinished(context.get_executor());

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        co_await firstStarted.await();
        auto outcome = co_await mutex.withLock("second", [&]() -> asio::awaitable<Outcome> {
          secondFinished.succeed();
          co_return Outcome::ok();
        });
        REQUIRE(outcome.hasValue());
        REQUIRE(secondFinished.done);
        releaseFirst.succeed();
        co_await firstDone.await();
        REQUIRE(mutex.size() == 0);
        co_return;
      },
      asio::detached);

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        auto outcome = co_await mutex.withLock("first", [&]() -> asio::awaitable<Outcome> {
          firstStarted.succeed();
          co_await releaseFirst.await();
          co_return Outcome::ok();
        });
        REQUIRE(outcome.hasValue());
        firstDone.succeed();
        co_return;
      },
      asio::detached);

  context.run();
  REQUIRE(firstDone.done);
  REQUIRE(secondFinished.done);
}

TEST_CASE("removes an interrupted waiter without dropping the holder lock", "[keyed-mutex]") {
  asio::io_context context;
  KeyedMutex mutex;
  Deferred firstStarted(context.get_executor());
  Deferred releaseFirst(context.get_executor());
  Deferred firstDone(context.get_executor());
  Deferred waiterDone(context.get_executor());
  bool interrupted = false;

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        auto outcome = co_await mutex.withLock("shared", [&]() -> asio::awaitable<Outcome> {
          firstStarted.succeed();
          co_await releaseFirst.await();
          co_return Outcome::ok();
        });
        REQUIRE(outcome.hasValue());
        firstDone.succeed();
        co_return;
      },
      asio::detached);

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        co_await firstStarted.await();
        auto signal = std::make_shared<asio::cancellation_signal>();
        asio::co_spawn(
            context,
            [&]() -> asio::awaitable<void> {
              try {
                auto outcome = co_await mutex.withLock("shared", []() -> asio::awaitable<Outcome> { return noop(); });
                REQUIRE(outcome.hasValue());
              } catch (const asio::system_error &) {
                interrupted = true;
              }
              waiterDone.succeed();
              co_return;
            },
            asio::bind_cancellation_slot(signal->slot(), asio::detached));
        co_await yieldNow();
        REQUIRE(mutex.size() == 1);
        signal->emit(asio::cancellation_type::all);
        for (int attempt = 0; attempt < 20 && !waiterDone.done; ++attempt) co_await yieldNow();
        REQUIRE(waiterDone.done);
        REQUIRE(interrupted);
        REQUIRE(mutex.size() == 1);
        releaseFirst.succeed();
        co_await firstDone.await();
        REQUIRE(mutex.size() == 0);
        co_return;
      },
      asio::detached);

  context.run();
  REQUIRE(firstDone.done);
  REQUIRE(waiterDone.done);
}
