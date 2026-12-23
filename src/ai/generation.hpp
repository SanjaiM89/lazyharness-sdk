#pragma once

#include <asio.hpp>
#include <asio/experimental/cancellation_condition.hpp>
#include <asio/experimental/parallel_group.hpp>

#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/schema/errors.hpp"
#include "ai/secret.hpp"
#include "util/clock.hpp"
#include "util/result.hpp"
#include "util/stream.hpp"

// Submitted media generations: status shapes, polling and progress streams.
// Effect's Clock is an injected util::Clock so tests can drive time.
namespace lazycode::ai::generation {

using Outcome = lazycode::Result<void, schema::AIError>;

// Options of a job call by ID (`status`, `result`, `cancel`): the call's own
// API key wins over the provider's.
struct JobOptions {
  std::optional<ApiKeyInput> apiKey;
};

// One status read of a submitted generation. `failed` carries the provider's
// failure; `cancelled` and `expired` jobs will never have a result.
struct Status {
  enum class State { running, completed, failed, cancelled, expired };

  State status = State::running;
  // running
  std::optional<double> progress;
  std::optional<double> window;
  std::optional<double> totalWindows;
  std::optional<double> renderedSeconds;
  std::optional<double> etaSeconds;
  std::optional<double> queuePosition;
  std::optional<double> queueWaitSeconds;
  std::optional<std::string> phase;
  std::optional<double> step;
  std::optional<double> totalSteps;
  std::optional<double> refineStep;
  std::optional<double> refineTotal;
  std::optional<std::vector<std::string>> previewUrls;
  // failed
  std::optional<schema::AIError> error;

  static Status running();
  static Status running(double progress);
  static Status completed();
  static Status failed(schema::AIError error);
  static Status cancelled();
  static Status expired();

  [[nodiscard]] bool isTerminal() const { return status != State::running; }

  bool operator==(const Status &) const = default;
};

// A submitted generation. Store `id` with the model to read the job later.
struct Job {
  std::string id;
};

template <class Response>
using StatusRead = std::function<asio::awaitable<lazycode::Result<Status, schema::AIError>>()>;

template <class Response>
using ResultRead = std::function<asio::awaitable<lazycode::Result<Response, schema::AIError>>()>;

// Route-owned operations for one generation, closed over its decoded job ID.
template <class Response>
struct Route {
  StatusRead<Response> status;
  ResultRead<Response> result;
  std::optional<std::function<asio::awaitable<Outcome>()>> cancel;
};

// A generation `start` just submitted: its job ID, the status the submission
// reported, and its operations.
template <class Response>
struct Started {
  std::string id;
  Status status;
  Route<Response> route;
};

// A duration input: milliseconds or an Effect-style duration string.
using Time = std::variant<std::chrono::milliseconds, std::string>;

struct Poll {
  // Between status reads; 5 seconds by default.
  std::optional<Time> interval;
  // For the whole wait; 10 minutes by default.
  std::optional<Time> timeout;
};

struct AwaitOptions {
  std::optional<Poll> poll;
};

// `Poll` with its durations parsed and defaults applied.
struct Polling {
  util::Duration interval{std::chrono::seconds(5)};
  util::Duration timeout{std::chrono::minutes(10)};
};

// Parses `options.poll` before a job is submitted; a duration that does not
// parse fails as an invalid request.
lazycode::Result<Polling, schema::AIError> polling(const std::optional<AwaitOptions> &options = std::nullopt);

// A progress observation of a running generation.
struct Observation {
  static constexpr std::string_view type = "generation-progress";

  std::string id;
  std::optional<double> progress;
  std::optional<double> window;
  std::optional<double> totalWindows;
  std::optional<double> renderedSeconds;
  std::optional<double> etaSeconds;
  std::optional<std::string> phase;
  std::optional<double> refineStep;
  std::optional<double> refineTotal;
  std::optional<std::vector<std::string>> previewUrls;

  bool operator==(const Observation &) const = default;
};

// What a result stream emits: a progress observation or an expanded result.
template <class A>
using Event = std::variant<Observation, A>;

// The timeout a generation reports when its wait deadline elapses.
schema::AIError timeoutError(const std::string &id, util::Duration timeout);

namespace detail {

template <class T>
asio::awaitable<std::optional<T>> asOptional(asio::awaitable<T> inner) {
  co_return std::optional<T>(co_await std::move(inner));
}

inline util::Duration toDuration(util::TimePoint::duration value) {
  return std::chrono::duration_cast<util::Duration>(value);
}

inline util::TimePoint::duration toClock(util::Duration value) {
  return std::chrono::duration_cast<util::TimePoint::duration>(value);
}

// Waits until `signal` requests a stop (forever when it cannot).
inline asio::awaitable<void> untilStop(std::stop_token signal) {
  const auto executor = co_await asio::this_coro::executor;
  if (signal.stop_requested()) co_return;
  struct State {
    explicit State(asio::any_io_executor executor) : timer(std::move(executor)) {}
    asio::steady_timer timer;
  };
  auto state = std::make_shared<State>(executor);
  state->timer.expires_at(util::TimePoint::max());
  std::stop_callback callback(signal, [state, executor] {
    asio::post(executor, [state] { state->timer.cancel(); });
  });
  std::error_code ignored;
  co_await state->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
}

// `work` raced against a sleep of `limit` on `clock`.
template <class T>
asio::awaitable<lazycode::Result<T, schema::AIError>> withTimeout(
    asio::awaitable<lazycode::Result<T, schema::AIError>> work, util::Duration limit, util::Clock clock,
    std::function<schema::AIError()> onTimeout) {
  using Work = lazycode::Result<T, schema::AIError>;
  const auto executor = co_await asio::this_coro::executor;
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor, asOptional(std::move(work)), asio::deferred),
      asio::co_spawn(executor, clock.sleep(limit), asio::deferred));
  const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
  if (std::get<0>(results)[0] == 0) co_return *std::get<2>(results);
  co_return Work::err(onTimeout());
}

// `work` bounded by the time left until `deadline`; fails before starting once
// it has passed.
template <class T>
asio::awaitable<lazycode::Result<T, schema::AIError>> within(
    std::function<asio::awaitable<lazycode::Result<T, schema::AIError>>()> work, util::TimePoint deadline,
    util::Clock clock, std::function<schema::AIError()> onTimeout) {
  using Work = lazycode::Result<T, schema::AIError>;
  const auto now = clock.now();
  if (now >= deadline) co_return Work::err(onTimeout());
  auto produced = work();
  co_return co_await withTimeout(std::move(produced), toDuration(deadline - now), clock, std::move(onTimeout));
}

// `work` unless `signal` stops first; nullopt means interrupted.
template <class T>
asio::awaitable<std::optional<lazycode::Result<T, schema::AIError>>> withStop(
    asio::awaitable<lazycode::Result<T, schema::AIError>> work, std::stop_token signal) {
  using Work = lazycode::Result<T, schema::AIError>;
  const auto executor = co_await asio::this_coro::executor;
  auto group = asio::experimental::make_parallel_group(
      asio::co_spawn(executor, asOptional(std::move(work)), asio::deferred),
      asio::co_spawn(executor, untilStop(signal), asio::deferred));
  const auto results = co_await group.async_wait(asio::experimental::wait_for_one(), asio::deferred);
  if (std::get<0>(results)[0] == 0) co_return std::optional<Work>(*std::get<2>(results));
  co_return std::nullopt;
}

// Runs an upstream cancellation, bounded and ignoring its outcome.
template <class Response>
asio::awaitable<void> bestEffortCancel(std::optional<std::function<asio::awaitable<Outcome>()>> cancel,
                                      util::Clock clock) {
  if (!cancel) co_return;
  auto cancelled = co_await withTimeout(
      (*cancel)(), util::Duration(std::chrono::seconds(5)), clock,
      [] {
        schema::Timeout reason;
        reason.message = "cancel timed out";
        reason.scope = schema::TimeoutScope::poll;
        return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
      });
  (void)cancelled;
}

// Whether this coroutine's cancellation state was triggered.
inline asio::awaitable<bool> cancellationRequested() {
  const auto state = co_await asio::this_coro::cancellation_state;
  co_return state.cancelled() != asio::cancellation_type::none;
}

// Poll until a terminal status, then read the result, all within `deadline`.
// The result is discarded when the caller's stop wins; this returns as soon
// as cancellation is observed.
template <class Response>
asio::awaitable<lazycode::Result<Response, schema::AIError>> pollAndRead(
    Started<Response> started, Polling poll, util::Clock clock, util::TimePoint deadline,
    std::shared_ptr<bool> terminal) {
  using Work = lazycode::Result<Response, schema::AIError>;
  while (!*terminal) {
    if (co_await cancellationRequested()) co_return Work::err(timeoutError(started.id, poll.timeout));
    auto current = co_await within<Status>(
        [&started] { return started.route.status(); }, deadline, clock,
        [&started, &poll] { return timeoutError(started.id, poll.timeout); });
    if (!current) co_return Work::err(std::move(current).error());
    *terminal = current.value().isTerminal();
    if (*terminal) break;
    const auto remaining = toDuration(deadline - clock.now());
    if (remaining.count() <= 0) co_return Work::err(timeoutError(started.id, poll.timeout));
    co_await clock.sleep(std::min(poll.interval, remaining));
  }
  co_return co_await within<Response>(
      [&started] { return started.route.result(); }, deadline, clock,
      [&started, &poll] { return timeoutError(started.id, poll.timeout); });
}

}  // namespace detail

// Polls a started generation until it reaches a terminal status, then fetches
// the result. Fails with a Timeout reason on deadline. An interrupted wait is
// ok(nullopt); it cancels the upstream job first unless the job was terminal.
template <class Response>
asio::awaitable<lazycode::Result<std::optional<Response>, schema::AIError>> wait(
    Started<Response> started, Polling poll, util::Clock clock, std::stop_token signal) {
  using OutcomeT = lazycode::Result<std::optional<Response>, schema::AIError>;
  const util::TimePoint deadline = clock.now() + detail::toClock(poll.timeout);
  auto terminal = std::make_shared<bool>(started.status.isTerminal());
  auto raced = co_await detail::withStop(detail::pollAndRead(started, poll, clock, deadline, terminal), signal);
  if (!raced) {
    if (!*terminal) co_await detail::bestEffortCancel<Response>(started.route.cancel, clock);
    co_return OutcomeT::ok(std::nullopt);
  }
  if (!raced->hasValue()) co_return OutcomeT::err(std::move(raced->error()));
  co_return OutcomeT::ok(std::optional<Response>(std::move(raced->value())));
}

// The wait on the process clock.
template <class Response>
asio::awaitable<lazycode::Result<std::optional<Response>, schema::AIError>> wait(
    Started<Response> started, Polling poll = {}, std::stop_token signal = {}) {
  co_return co_await wait(std::move(started), poll,
                          util::systemClock(co_await asio::this_coro::executor), signal);
}

// Progress observations of a started generation, then the expanded result.
// Each poll, each sleep between polls and the result fetch are bounded by the
// time remaining until `poll.timeout`. Dropping the stream while the job is
// running cancels it upstream.
template <class Response, class Expand>
util::Stream<Event<typename std::invoke_result_t<Expand &, const Response &>::value_type>, schema::AIError>
resultEvents(Started<Response> started, Expand expand, Polling poll, util::Clock clock,
             std::stop_token signal = {}) {
  using A = typename std::invoke_result_t<Expand &, const Response &>::value_type;
  using Item = typename util::Stream<Event<A>, schema::AIError>::Item;
  struct State {
    Started<Response> started;
    std::function<std::vector<A>(const Response &)> expand;
    Polling poll;
    util::Clock clock;
    std::stop_token signal;
    asio::any_io_executor executor;
    std::optional<util::TimePoint> deadline;
    std::optional<util::TimePoint> lastPoll;
    std::deque<Event<A>> pending;
    bool terminal = false;
    bool finished = false;
    bool failed = false;

    ~State() {
      // Mirrors upstream's onExit: cancel when the stream closes while the
      // job is still running and the close was not a failure.
      if (terminal || failed) return;
      auto cancel = started.route.cancel;
      if (!cancel) return;
      auto clockCopy = clock;
      asio::co_spawn(executor,
                     detail::bestEffortCancel<Response>(cancel, std::move(clockCopy)),
                     asio::detached);
    }
  };
  auto state = std::make_shared<State>();
  state->started = std::move(started);
  state->expand = std::function<std::vector<A>(const Response &)>(std::move(expand));
  state->poll = poll;
  state->clock = std::move(clock);
  state->signal = signal;
  state->executor = asio::system_executor();

  return util::Stream<Event<A>, schema::AIError>([state]() mutable -> asio::awaitable<Item> {
    const auto st = state;
    st->executor = co_await asio::this_coro::executor;
    if (st->signal.stop_requested()) {
      st->finished = true;
      co_return Item::ok(std::nullopt);
    }
    if (!st->pending.empty()) {
      Event<A> event = std::move(st->pending.front());
      st->pending.pop_front();
      co_return Item::ok(std::move(event));
    }
    if (st->finished) co_return Item::ok(std::nullopt);
    if (!st->deadline) st->deadline = st->clock.now() + detail::toClock(st->poll.timeout);

    auto readResult = [&]() -> asio::awaitable<Item> {
      auto raced = co_await detail::withStop(
          detail::within<Response>([&] { return st->started.route.result(); }, *st->deadline, st->clock,
                                   [&] { return timeoutError(st->started.id, st->poll.timeout); }),
          st->signal);
      if (!raced) {
        st->finished = true;
        co_return Item::ok(std::nullopt);
      }
      auto result = std::move(*raced);
      if (!result) {
        st->failed = true;
        co_return Item::err(std::move(result).error());
      }
      for (auto &expanded : st->expand(result.value())) st->pending.push_back(Event<A>(std::move(expanded)));
      st->finished = true;
      if (st->pending.empty()) co_return Item::ok(std::nullopt);
      Event<A> event = std::move(st->pending.front());
      st->pending.pop_front();
      co_return Item::ok(std::move(event));
    };

    // Sleeps on the clock unless the caller stops the stream first; false
    // means interrupted.
    auto sleepBounded = [&](util::Duration duration) -> asio::awaitable<bool> {
      auto raced = co_await detail::withStop(
          [duration, clock = st->clock]() -> asio::awaitable<lazycode::Result<void, schema::AIError>> {
            co_await clock.sleep(duration);
            co_return lazycode::Result<void, schema::AIError>::ok();
          }(),
          st->signal);
      co_return raced.has_value();
    };

    if (!st->terminal && st->started.status.isTerminal()) st->terminal = true;
    if (st->terminal) co_return co_await readResult();

    if (st->lastPoll) {
      const auto remaining = detail::toDuration(*st->deadline - st->clock.now());
      const auto elapsed = detail::toDuration(st->clock.now() - *st->lastPoll);
      const auto needed = st->poll.interval - elapsed;
      if (needed.count() > 0) {
        if (remaining.count() <= 0) {
          st->failed = true;
          co_return Item::err(timeoutError(st->started.id, st->poll.timeout));
        }
        if (!co_await sleepBounded(std::min(needed, remaining))) {
          st->finished = true;
          co_return Item::ok(std::nullopt);
        }
      }
    }

    auto raced = co_await detail::withStop(
        detail::within<Status>([&] { return st->started.route.status(); }, *st->deadline, st->clock,
                               [&] { return timeoutError(st->started.id, st->poll.timeout); }),
        st->signal);
    if (!raced) {
      st->finished = true;
      co_return Item::ok(std::nullopt);
    }
    auto current = std::move(*raced);
    if (!current) {
      st->failed = true;
      co_return Item::err(std::move(current).error());
    }
    st->lastPoll = st->clock.now();
    const Status &status = current.value();
    if (status.isTerminal()) {
      st->terminal = true;
      co_return co_await readResult();
    }
    // A stop that arrived with the frame wins over emitting it.
    if (st->signal.stop_requested()) {
      st->finished = true;
      co_return Item::ok(std::nullopt);
    }
    Observation observation;
    observation.id = st->started.id;
    observation.progress = status.progress;
    observation.window = status.window;
    observation.totalWindows = status.totalWindows;
    observation.renderedSeconds = status.renderedSeconds;
    observation.etaSeconds = status.etaSeconds;
    observation.phase = status.phase;
    observation.refineStep = status.refineStep;
    observation.refineTotal = status.refineTotal;
    observation.previewUrls = status.previewUrls;
    co_return Item::ok(Event<A>(std::move(observation)));
  });
}

}  // namespace lazycode::ai::generation
