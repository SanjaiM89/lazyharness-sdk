#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <asio.hpp>
#include <asio/experimental/cancellation_condition.hpp>
#include <asio/experimental/parallel_group.hpp>

#include "ai/generation.hpp"
#include "util/clock.hpp"

namespace {

namespace gen = lazycode::ai::generation;
namespace ais = lazycode::ai::schema;
using lazycode::util::Duration;
using lazycode::util::ManualClock;

template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

// Runs `work` and `driver` together until both finish, returning the work's
// result. The driver sees whether the work finished.
template <class T>
std::optional<T> drive(asio::io_context &context, asio::awaitable<T> work,
                       std::function<asio::awaitable<void>(std::function<bool()>)> driver) {
  context.restart();
  auto output = std::make_shared<std::optional<T>>();
  const auto done = [output] { return output->has_value(); };
  auto body = [&context, work = std::move(work), driver = std::move(driver), output,
               done]() mutable -> asio::awaitable<void> {
    auto group = asio::experimental::make_parallel_group(
        asio::co_spawn(context, asOptional(std::move(work)), asio::deferred),
        asio::co_spawn(context, driver(done), asio::deferred));
    const auto results = co_await group.async_wait(asio::experimental::wait_for_all(), asio::deferred);
    *output = std::move(*std::get<2>(results));
  };
  asio::co_spawn(context, body(), asio::detached);
  context.run();
  return *output;
}

// Advances the clock in small steps until `total` elapses or the work
// finishes. Small steps because a sleeper registers only after its prior
// continuation ran, one event-loop turn after the time it was decided.
asio::awaitable<void> advance(ManualClock &clock, std::function<bool()> done, Duration total,
                             Duration step = Duration(50)) {
  for (int index = 0; index < static_cast<int>(total.count() / step.count()) && !done(); ++index) {
    co_await clock.adjust(step);
  }
}

// Keeps advancing until the work finishes, for interruption paths whose
// cancel may need its own bounded timeout.
asio::awaitable<void> settle(ManualClock &clock, std::function<bool()> done) {
  for (int round = 0; round < 5 && !done(); ++round) co_await advance(clock, done, Duration(5000));
}

// A latch a coroutine opens and another awaits.
struct Gate {
  explicit Gate(asio::any_io_executor executor) : timer(std::move(executor)) {
    timer.expires_at(lazycode::util::TimePoint::max());
  }

  void open() {
    opened = true;
    timer.cancel();
  }

  asio::awaitable<void> wait() {
    if (opened) co_return;
    std::error_code ignored;
    co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  }

  asio::steady_timer timer;
  bool opened = false;
};

asio::awaitable<void> never() {
  asio::steady_timer timer(co_await asio::this_coro::executor);
  timer.expires_at(lazycode::util::TimePoint::max());
  std::error_code ignored;
  co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
}

// In-memory generation route whose status advances through `statuses` on
// every poll, like upstream's scriptedRoute.
class ScriptedRoute {
 public:
  ScriptedRoute(std::vector<gen::Status> statuses, std::string result)
      : statuses_(std::move(statuses)), result_(std::move(result)) {}

  gen::Route<std::string> route() {
    gen::Route<std::string> route;
    route.status = [this]() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
      ++polls;
      co_return lazycode::Result<gen::Status, ais::AIError>::ok(current());
    };
    route.result = [this]() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
      const gen::Status status = current();
      if (status.status == gen::Status::State::completed) {
        co_return lazycode::Result<std::string, ais::AIError>::ok(result_);
      }
      if (status.status == gen::Status::State::failed && status.error) {
        co_return lazycode::Result<std::string, ais::AIError>::err(*status.error);
      }
      ais::InvalidOutput reason;
      reason.message = "Generation ended " + std::string(stateName(status.status));
      co_return lazycode::Result<std::string, ais::AIError>::err(
          ais::AIError{ais::AIErrorReason{reason}, std::nullopt});
    };
    return route;
  }

  int polls = 0;

 private:
  static std::string stateName(gen::Status::State state) {
    switch (state) {
      case gen::Status::State::running:
        return "running";
      case gen::Status::State::completed:
        return "completed";
      case gen::Status::State::failed:
        return "failed";
      case gen::Status::State::cancelled:
        return "cancelled";
      case gen::Status::State::expired:
        return "expired";
    }
    return "unknown";
  }

  gen::Status current() const {
    const gen::Status &base =
        statuses_[std::min<std::size_t>(static_cast<std::size_t>(std::max(polls - 1, 0)), statuses_.size() - 1)];
    if (base.status != gen::Status::State::running) return base;
    gen::Status running = base;
    running.progress = static_cast<double>(polls) / static_cast<double>(statuses_.size());
    return running;
  }

  std::vector<gen::Status> statuses_;
  std::string result_;
};

gen::Polling pollOf(std::optional<std::chrono::milliseconds> interval,
                    std::optional<std::chrono::milliseconds> timeout) {
  gen::Poll poll;
  if (interval) poll.interval = gen::Time{*interval};
  if (timeout) poll.timeout = gen::Time{*timeout};
  auto parsed = gen::polling(gen::AwaitOptions{poll});
  REQUIRE(parsed);
  return parsed.value();
}

template <class T, class E>
asio::awaitable<lazycode::Result<std::vector<T>, E>> collect(lazycode::util::Stream<T, E> stream) {
  std::vector<T> out;
  while (true) {
    auto item = co_await stream.next();
    if (!item) co_return lazycode::Result<std::vector<T>, E>::err(std::move(item).error());
    if (!item->has_value()) break;
    out.push_back(std::move(**item));
  }
  co_return lazycode::Result<std::vector<T>, E>::ok(std::move(out));
}

}  // namespace

TEST_CASE("polls running → completed and returns the result", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  ScriptedRoute scripted({gen::Status::running(), gen::Status::running(), gen::Status::completed()}, "done");
  gen::Started<std::string> started{"gen_1", gen::Status::running(), scripted.route()};
  const auto poll = pollOf(std::chrono::milliseconds(1000), std::nullopt);

  auto result = drive(
      context,
      gen::wait(started, poll, clock->clock(), std::stop_token{}),
      [clock](std::function<bool()> done) -> asio::awaitable<void> { co_await advance(*clock, done, Duration(3000)); });
  REQUIRE(result.has_value());
  REQUIRE(result->hasValue());
  REQUIRE(result->value() == std::optional<std::string>("done"));
  REQUIRE(scripted.polls == 3);
}

TEST_CASE("reads the result without polling when the submission already finished", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  ScriptedRoute scripted({gen::Status::completed()}, "done");
  scripted.polls = 1;
  gen::Started<std::string> started{"gen_1", gen::Status::completed(), scripted.route()};

  auto result = drive(
      context,
      gen::wait(started, gen::Polling{}, clock->clock(), std::stop_token{}),
      [](std::function<bool()>) -> asio::awaitable<void> { co_return; });
  REQUIRE(result.has_value());
  REQUIRE(result->hasValue());
  REQUIRE(result->value() == std::optional<std::string>("done"));
  REQUIRE(scripted.polls == 1);
}

TEST_CASE("fails with a Timeout reason when the generation never finishes", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  ScriptedRoute scripted({gen::Status::running()}, "never");
  gen::Started<std::string> started{"gen_1", gen::Status::running(), scripted.route()};

  auto result = drive(
      context,
      gen::wait(started, pollOf(std::chrono::milliseconds(1000), std::chrono::milliseconds(5000)),
                clock->clock(), std::stop_token{}),
      [clock](std::function<bool()> done) -> asio::awaitable<void> { co_await advance(*clock, done, Duration(6000)); });
  REQUIRE(result.has_value());
  REQUIRE(!result->hasValue());
  REQUIRE(ais::tag(result->error().reason) == "Timeout");
  const auto &reason = std::get<ais::Timeout>(result->error().reason);
  REQUIRE(reason.timeoutMs == std::optional<uint32_t>(5000));
  REQUIRE(result->error().message().find("gen_1") != std::string::npos);
  REQUIRE(scripted.polls > 1);

  ScriptedRoute subMilli({gen::Status::running()}, "never");
  gen::Started<std::string> subStarted{"gen_1", gen::Status::running(), subMilli.route()};
  auto subResult = drive(
      context,
      gen::wait(subStarted,
                *gen::polling(gen::AwaitOptions{
                    gen::Poll{gen::Time{std::string("1 second")}, gen::Time{std::string("500 micros")}}}),
                clock->clock(), std::stop_token{}),
      [clock](std::function<bool()> done) -> asio::awaitable<void> {
        co_await advance(*clock, done, Duration(1), Duration(0.1));
      });
  REQUIRE(subResult.has_value());
  REQUIRE(!subResult->hasValue());
  const auto &subReason = std::get<ais::Timeout>(subResult->error().reason);
  REQUIRE(subReason.scope == std::optional<ais::TimeoutScope>(ais::TimeoutScope::poll));
  REQUIRE(subReason.timeoutMs == std::optional<uint32_t>(1));
  REQUIRE(!ais::isRetryable(subResult->error().reason));
}

TEST_CASE("fails an event stream at the deadline even when a status poll hangs", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  gen::Started<std::string> started;
  started.id = "gen_1";
  started.status = gen::Status::running();
  started.route.status = []() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
    co_await never();
    co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running());
  };
  started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
    co_return lazycode::Result<std::string, ais::AIError>::ok("never");
  };

  auto collected = drive(
      context,
      collect(gen::resultEvents(started, [](const std::string &value) { return std::vector<std::string>{value}; },
                                pollOf(std::chrono::milliseconds(1000), std::chrono::milliseconds(5000)),
                                clock->clock())),
      [clock](std::function<bool()> done) -> asio::awaitable<void> { co_await advance(*clock, done, Duration(6000)); });
  REQUIRE(collected.has_value());
  REQUIRE(!collected->hasValue());
  REQUIRE(ais::tag(collected->error().reason) == "Timeout");
}

TEST_CASE("fails an event stream at the deadline when the poll interval is longer than the timeout",
          "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  ScriptedRoute scripted({gen::Status::running()}, "never");
  gen::Started<std::string> started{"gen_1", gen::Status::running(), scripted.route()};

  auto collected = drive(
      context,
      collect(gen::resultEvents(started, [](const std::string &value) { return std::vector<std::string>{value}; },
                                pollOf(std::chrono::milliseconds(30000), std::chrono::milliseconds(10000)),
                                clock->clock())),
      [clock](std::function<bool()> done) -> asio::awaitable<void> {
        co_await advance(*clock, done, Duration(9000));
        REQUIRE(!done());
        co_await advance(*clock, done, Duration(1000));
      });
  REQUIRE(collected.has_value());
  REQUIRE(!collected->hasValue());
  REQUIRE(ais::tag(collected->error().reason) == "Timeout");
  REQUIRE(scripted.polls == 1);
}

TEST_CASE("surfaces the route failure body for failed generations", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  ais::InvalidOutput failure;
  failure.message = "Generation ended failed";
  ScriptedRoute scripted({gen::Status::running(), gen::Status::failed(ais::AIError{ais::AIErrorReason{failure}, std::nullopt})},
                         "unused");
  gen::Started<std::string> started{"gen_1", gen::Status::running(), scripted.route()};

  auto result = drive(
      context,
      gen::wait(started, pollOf(std::chrono::milliseconds(1000), std::nullopt), clock->clock(), std::stop_token{}),
      [clock](std::function<bool()> done) -> asio::awaitable<void> { co_await advance(*clock, done, Duration(2000)); });
  REQUIRE(result.has_value());
  REQUIRE(!result->hasValue());
  REQUIRE(ais::tag(result->error().reason) == "InvalidOutput");
  REQUIRE(result->error().message().find("Generation ended failed") != std::string::npos);
}

TEST_CASE("streams a progress event per running poll, then the expanded result", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  ScriptedRoute scripted({gen::Status::running(), gen::Status::running(), gen::Status::completed()}, "done");
  gen::Started<std::string> started{"gen_1", gen::Status::running(), scripted.route()};

  auto collected = drive(
      context,
      collect(gen::resultEvents(started, [](const std::string &value) { return std::vector<std::string>{value}; },
                                pollOf(std::chrono::milliseconds(1000), std::nullopt), clock->clock())),
      [clock](std::function<bool()> done) -> asio::awaitable<void> { co_await advance(*clock, done, Duration(3000)); });
  REQUIRE(collected.has_value());
  REQUIRE(collected->hasValue());
  const std::vector<gen::Event<std::string>> expected{
      gen::Event<std::string>(gen::Observation{.id = "gen_1", .progress = 1.0 / 3.0}),
      gen::Event<std::string>(gen::Observation{.id = "gen_1", .progress = 2.0 / 3.0}),
      gen::Event<std::string>(std::string("done")),
  };
  REQUIRE(collected->value() == expected);
}

TEST_CASE("cancels the upstream job when wait is interrupted during polling", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  Gate polled(context.get_executor());
  int cancelled = 0;
  gen::Started<std::string> started;
  started.id = "gen_1";
  started.status = gen::Status::running();
  started.route.status = [&polled]() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
    polled.open();
    co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running());
  };
  started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
    co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
  };
  started.route.cancel = [&cancelled]() -> asio::awaitable<gen::Outcome> {
    ++cancelled;
    co_return gen::Outcome::ok();
  };
  std::stop_source source;

  auto result = drive(
      context,
      gen::wait(started, pollOf(std::chrono::milliseconds(10000), std::nullopt), clock->clock(), source.get_token()),
      [&polled, &source, clock](std::function<bool()> done) -> asio::awaitable<void> {
        co_await polled.wait();
        source.request_stop();
        co_await settle(*clock, done);
      });
  REQUIRE(result.has_value());
  REQUIRE(result->hasValue());
  REQUIRE(!result->value().has_value());
  REQUIRE(cancelled == 1);
}

TEST_CASE("does not mask interruption when cancel fails and bounds a hung cancel", "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  {
    Gate polled(context.get_executor());
    gen::Started<std::string> started;
    started.id = "gen_fail";
    started.status = gen::Status::running();
    started.route.status = [&polled]() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
      polled.open();
      co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running());
    };
    started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
      co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
    };
    started.route.cancel = []() -> asio::awaitable<gen::Outcome> {
      ais::Provider reason;
      reason.message = "boom";
      reason.problem = ais::ProviderProblem::internal;
      co_return gen::Outcome::err(ais::AIError{ais::AIErrorReason{reason}, std::nullopt});
    };
    std::stop_source source;
    auto result = drive(
        context,
        gen::wait(started, pollOf(std::chrono::milliseconds(10000), std::nullopt), clock->clock(), source.get_token()),
        [&polled, &source, clock](std::function<bool()> done) -> asio::awaitable<void> {
          co_await polled.wait();
          source.request_stop();
          co_await settle(*clock, done);
        });
    REQUIRE(result.has_value());
    REQUIRE(result->hasValue());
    REQUIRE(!result->value().has_value());
  }

  {
    Gate polled(context.get_executor());
    Gate cancelStarted(context.get_executor());
    gen::Started<std::string> started;
    started.id = "gen_hang";
    started.status = gen::Status::running();
    started.route.status = [&polled]() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
      polled.open();
      co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running());
    };
    started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
      co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
    };
    started.route.cancel = [&cancelStarted]() -> asio::awaitable<gen::Outcome> {
      cancelStarted.open();
      co_await never();
      co_return gen::Outcome::ok();
    };
    std::stop_source source;
    auto result = drive(
        context,
        gen::wait(started, pollOf(std::chrono::milliseconds(10000), std::nullopt), clock->clock(), source.get_token()),
        [&polled, &cancelStarted, &source, clock](std::function<bool()> done) -> asio::awaitable<void> {
          co_await polled.wait();
          source.request_stop();
          co_await cancelStarted.wait();
          co_await settle(*clock, done);
        });
    REQUIRE(result.has_value());
    REQUIRE(result->hasValue());
    REQUIRE(!result->value().has_value());
  }
}

TEST_CASE("does not cancel when wait completes normally or is interrupted after reaching a terminal status",
          "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  int cancelled = 0;
  Gate resultStarted(context.get_executor());
  gen::Started<std::string> started;
  started.id = "gen_done";
  started.status = gen::Status::running();
  started.route.status = []() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
    co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::completed());
  };
  started.route.result = [&resultStarted]() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
    resultStarted.open();
    co_await never();
    co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
  };
  started.route.cancel = [&cancelled]() -> asio::awaitable<gen::Outcome> {
    ++cancelled;
    co_return gen::Outcome::ok();
  };
  std::stop_source source;

  auto result = drive(
      context,
      gen::wait(started, pollOf(std::chrono::milliseconds(1000), std::nullopt), clock->clock(), source.get_token()),
      [&resultStarted, &source, clock](std::function<bool()> done) -> asio::awaitable<void> {
        co_await resultStarted.wait();
        source.request_stop();
        co_await settle(*clock, done);
      });
  REQUIRE(result.has_value());
  REQUIRE(result->hasValue());
  REQUIRE(!result->value().has_value());
  REQUIRE(cancelled == 0);
}

TEST_CASE("cancels the upstream job when resultEvents is interrupted or closed early while running",
          "[generation]") {
  asio::io_context context;
  auto clock = std::make_shared<ManualClock>(context.get_executor());
  int cancelled = 0;

  // Closed early: take(1) by pulling once and dropping the stream.
  {
    gen::Started<std::string> started;
    started.id = "gen_stream";
    started.status = gen::Status::running();
    started.route.status = []() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
      co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running(0.25));
    };
    started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
      co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
    };
    started.route.cancel = [&cancelled]() -> asio::awaitable<gen::Outcome> {
      ++cancelled;
      co_return gen::Outcome::ok();
    };
    auto stream = gen::resultEvents(started, [](const std::string &value) { return std::vector<std::string>{value}; },
                                    pollOf(std::chrono::milliseconds(10000), std::nullopt), clock->clock());
    std::optional<gen::Event<std::string>> first;
    asio::co_spawn(
        context,
        [&stream, &first]() -> asio::awaitable<void> {
          auto item = co_await stream.next();
          if (item && item->has_value()) first = std::move(**item);
          co_return;
        },
        asio::detached);
    context.run();
    REQUIRE(first.has_value());
    REQUIRE(std::holds_alternative<gen::Observation>(*first));
    REQUIRE(std::get<gen::Observation>(*first).progress == 0.25);
    stream = {};
    context.restart();
    context.run();
    REQUIRE(cancelled == 1);
  }

  // Interrupted mid-poll.
  {
    Gate polled(context.get_executor());
    std::stop_source source;
    gen::Started<std::string> started;
    started.id = "gen_stream_int";
    started.status = gen::Status::running();
    started.route.status = [&polled]() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
      polled.open();
      co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running());
    };
    started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
      co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
    };
    started.route.cancel = [&cancelled]() -> asio::awaitable<gen::Outcome> {
      ++cancelled;
      co_return gen::Outcome::ok();
    };
    auto result = drive(
        context,
        collect(gen::resultEvents(
            started, [](const std::string &value) { return std::vector<std::string>{value}; },
            pollOf(std::chrono::milliseconds(10000), std::nullopt), clock->clock(), source.get_token())),
        [&polled, &source, clock](std::function<bool()> done) -> asio::awaitable<void> {
          co_await polled.wait();
          source.request_stop();
          co_await settle(*clock, done);
        });
    REQUIRE(result.has_value());
    REQUIRE(result->hasValue());
    REQUIRE(result->value().empty());
    REQUIRE(cancelled == 2);
  }

  // A poll timeout fails without sending a spurious cancel.
  {
    gen::Started<std::string> started;
    started.id = "gen_stream_to";
    started.status = gen::Status::running();
    started.route.status = []() -> asio::awaitable<lazycode::Result<gen::Status, ais::AIError>> {
      co_return lazycode::Result<gen::Status, ais::AIError>::ok(gen::Status::running(0.25));
    };
    started.route.result = []() -> asio::awaitable<lazycode::Result<std::string, ais::AIError>> {
      co_return lazycode::Result<std::string, ais::AIError>::ok("unused");
    };
    started.route.cancel = [&cancelled]() -> asio::awaitable<gen::Outcome> {
      ++cancelled;
      co_return gen::Outcome::ok();
    };
    auto result = drive(
        context,
        collect(gen::resultEvents(
            started, [](const std::string &value) { return std::vector<std::string>{value}; },
            pollOf(std::chrono::milliseconds(10000), std::chrono::milliseconds(5000)), clock->clock())),
        [clock](std::function<bool()> done) -> asio::awaitable<void> { co_await advance(*clock, done, Duration(5000)); });
    REQUIRE(result.has_value());
    REQUIRE(!result->hasValue());
    REQUIRE(ais::tag(result->error().reason) == "Timeout");
    REQUIRE(cancelled == 2);
  }
}
