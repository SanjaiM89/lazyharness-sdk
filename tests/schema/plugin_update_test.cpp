#include <catch2/catch_test_macros.hpp>

#include <asio.hpp>

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "schema/plugin_update.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::plugin_update;
using lazycode::Result;

namespace {

template <class T>
T run(asio::io_context &context, asio::awaitable<T> work) {
  context.restart();
  auto future = asio::co_spawn(context, std::move(work), asio::use_future);
  context.run();
  return future.get();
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

asio::awaitable<void> yieldNow() {
  asio::steady_timer timer(co_await asio::this_coro::executor);
  timer.expires_after(std::chrono::milliseconds(0));
  co_await timer.async_wait(asio::use_awaitable);
}

}  // namespace

TEST_CASE("plugin update interval is 24 hours and ticks number each interval", "[plugin-update]") {
  CHECK(interval == 86'400'000);
  std::vector<std::int64_t> intervals;
  Npm npm;
  Service service(std::move(npm), {}, [&intervals](std::int64_t cycle) { intervals.push_back(cycle); });
  CHECK(service.cycle() == 0);
  CHECK(service.tick() == 1);
  CHECK(service.tick() == 2);
  CHECK(intervals == std::vector<std::int64_t>{1, 2});
}

TEST_CASE("plugin update caches check results per interval and refresh bypasses the cache", "[plugin-update]") {
  asio::io_context context;
  int checks = 0;
  bool available = true;
  bool failing = false;
  std::vector<Change> changes;
  std::vector<std::string> warnings;
  Npm npm;
  npm.check = [&](const std::string &) -> asio::awaitable<Result<bool, std::string>> {
    ++checks;
    if (failing) co_return Result<bool, std::string>::err("registry down");
    co_return Result<bool, std::string>::ok(available);
  };
  Service service(
      std::move(npm), [&changes](const Change &change) { changes.push_back(change); }, {},
      [&warnings](const std::string &target, const std::string &cause) {
        warnings.push_back(target + ": " + cause);
      });

  CHECK(run(context, service.check("pkg")) == true);
  CHECK(checks == 1);
  REQUIRE(changes.size() == 1);
  CHECK(changes.back() == Change{"pkg", true, false});

  // A second check in the same interval reuses the stored result.
  CHECK(run(context, service.check("pkg")) == true);
  CHECK(checks == 1);
  CHECK(changes.size() == 1);

  // The next interval asks the registry again; an unchanged result emits nothing.
  CHECK(service.tick() == 1);
  CHECK(run(context, service.check("pkg")) == true);
  CHECK(checks == 2);
  CHECK(changes.size() == 1);

  // refresh asks the registry even inside a fresh interval.
  available = false;
  CHECK(run(context, service.check("pkg", true)) == false);
  CHECK(checks == 3);
  REQUIRE(changes.size() == 2);
  CHECK(changes.back() == Change{"pkg", false, false});

  // A failed check logs a warning and keeps the previous value.
  failing = true;
  CHECK(run(context, service.check("pkg", true)) == false);
  CHECK(checks == 4);
  CHECK(changes.size() == 2);
  REQUIRE(warnings.size() == 1);
  CHECK(warnings[0] == "pkg: registry down");

  // The failed refresh still stored the value for this interval, so a plain
  // check stays cached until the next tick.
  CHECK(run(context, service.check("pkg")) == false);
  CHECK(checks == 4);

  failing = false;
  available = true;
  CHECK(service.tick() == 2);
  CHECK(run(context, service.check("pkg")) == true);
  CHECK(checks == 5);
  REQUIRE(changes.size() == 3);
  CHECK(changes.back() == Change{"pkg", true, false});
}

TEST_CASE("plugin update publishes updating state and clears the cached status on success", "[plugin-update]") {
  asio::io_context context;
  int checks = 0;
  bool updateFails = false;
  std::vector<std::string> updated;
  std::vector<Change> changes;
  Npm npm;
  npm.check = [&](const std::string &) -> asio::awaitable<Result<bool, std::string>> {
    ++checks;
    co_return Result<bool, std::string>::ok(true);
  };
  npm.update = [&](const std::string &target) -> asio::awaitable<Result<void, std::string>> {
    updated.push_back(target);
    if (updateFails) co_return Result<void, std::string>::err("install failed");
    co_return Result<void, std::string>::ok();
  };
  Service service(std::move(npm), [&changes](const Change &change) { changes.push_back(change); });

  REQUIRE(run(context, service.check("pkg")) == true);
  CHECK(checks == 1);
  changes.clear();

  CHECK(run(context, service.update("pkg")).hasValue());
  CHECK(updated == std::vector<std::string>{"pkg"});
  REQUIRE(changes.size() == 2);
  CHECK(changes[0] == Change{"pkg", true, true});
  CHECK(changes[1] == Change{"pkg", false, false});

  // Success clears the cached status, so the next check in this interval asks
  // the registry again and reports the still-available update.
  changes.clear();
  CHECK(run(context, service.check("pkg")) == true);
  CHECK(checks == 2);
  REQUIRE(changes.size() == 1);
  CHECK(changes[0] == Change{"pkg", true, false});

  // A failed update keeps the cached outdated state and reports it back.
  updateFails = true;
  changes.clear();
  const auto failed = run(context, service.update("pkg"));
  REQUIRE_FALSE(failed.hasValue());
  CHECK(failed.error() == "install failed");
  REQUIRE(changes.size() == 2);
  CHECK(changes[0] == Change{"pkg", true, true});
  CHECK(changes[1] == Change{"pkg", true, false});

  CHECK(run(context, service.check("pkg")) == true);
  CHECK(checks == 2);
  CHECK(changes.size() == 2);
}

TEST_CASE("plugin update failure without a cached status keeps outdated false", "[plugin-update]") {
  asio::io_context context;
  std::vector<Change> changes;
  Npm npm;
  npm.update = [](const std::string &) -> asio::awaitable<Result<void, std::string>> {
    co_return Result<void, std::string>::err("boom");
  };
  Service service(std::move(npm), [&changes](const Change &change) { changes.push_back(change); });

  const auto result = run(context, service.update("pkg"));
  REQUIRE_FALSE(result.hasValue());
  CHECK(result.error() == "boom");
  REQUIRE(changes.size() == 2);
  CHECK(changes[0] == Change{"pkg", false, true});
  CHECK(changes[1] == Change{"pkg", false, false});
}

TEST_CASE("plugin update serializes one target while other targets proceed independently", "[plugin-update]") {
  asio::io_context context;
  Deferred updateStarted(context.get_executor());
  Deferred releaseUpdate(context.get_executor());
  Deferred updateDone(context.get_executor());
  Deferred checkAStarted(context.get_executor());
  Deferred checkADone(context.get_executor());
  Deferred checkBFinished(context.get_executor());
  int checkACalls = 0;
  std::vector<Change> changes;

  Npm npm;
  npm.update = [&](const std::string &) -> asio::awaitable<Result<void, std::string>> {
    updateStarted.succeed();
    co_await releaseUpdate.await();
    co_return Result<void, std::string>::ok();
  };
  npm.check = [&](const std::string &target) -> asio::awaitable<Result<bool, std::string>> {
    if (target == "a") {
      ++checkACalls;
      checkAStarted.succeed();
    } else {
      checkBFinished.succeed();
    }
    co_return Result<bool, std::string>::ok(true);
  };
  Service service(std::move(npm), [&changes](const Change &change) { changes.push_back(change); });

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        auto result = co_await service.update("a");
        REQUIRE(result.hasValue());
        updateDone.succeed();
        co_return;
      },
      asio::detached);

  asio::co_spawn(
      context,
      [&]() -> asio::awaitable<void> {
        co_await updateStarted.await();
        asio::co_spawn(
            context,
            [&]() -> asio::awaitable<void> {
              CHECK(co_await service.check("a"));
              REQUIRE(checkACalls == 1);
              checkADone.succeed();
              co_return;
            },
            asio::detached);

        asio::co_spawn(
            context,
            [&]() -> asio::awaitable<void> {
              CHECK(co_await service.check("b"));
              co_return;
            },
            asio::detached);

        co_await yieldNow();
        // The update holds target a's lock, so its check is still queued while
        // the independent target b has already completed.
        REQUIRE_FALSE(checkAStarted.done);
        REQUIRE(checkBFinished.done);

        releaseUpdate.succeed();
        co_await updateDone.await();
        co_await checkADone.await();
        REQUIRE(checkAStarted.done);
        REQUIRE(checkACalls == 1);
        co_return;
      },
      asio::detached);

  context.run();
  REQUIRE(updateDone.done);
  REQUIRE(checkADone.done);
  REQUIRE(checkBFinished.done);
  // updating=true, b's independent change, final update state, then a's check.
  REQUIRE(changes.size() == 4);
  CHECK(changes[0] == Change{"a", false, true});
  CHECK(changes[1] == Change{"b", true, false});
  CHECK(changes[2] == Change{"a", false, false});
  CHECK(changes[3] == Change{"a", true, false});
}
