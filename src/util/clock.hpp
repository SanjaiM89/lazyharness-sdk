#pragma once

#include <asio.hpp>

#include <chrono>
#include <functional>
#include <memory>
#include <vector>

namespace lazycode::util {

// Effect's Duration: milliseconds, keeping fractions.
using Duration = std::chrono::duration<double, std::milli>;
using TimePoint = std::chrono::steady_clock::time_point;

// Effect's Clock service: the current time and sleeping. Injected so tests can
// drive time deterministically, like Effect's TestClock.
struct Clock {
  std::function<TimePoint()> now;
  std::function<asio::awaitable<void>(Duration)> sleep;
};

// The process clock: steady time and asio timers on `executor`.
Clock systemClock(asio::any_io_executor executor);

// A clock that only moves when its owner calls `adjust`: sleepers wait on
// timers that `adjust` fires as time reaches their deadline.
class ManualClock : public std::enable_shared_from_this<ManualClock> {
 public:
  explicit ManualClock(asio::any_io_executor executor) : executor_(std::move(executor)) {}

  ManualClock(const ManualClock &) = delete;
  ManualClock &operator=(const ManualClock &) = delete;

  // The Clock view of this object; it keeps the clock alive.
  Clock clock();

  TimePoint now() const { return now_; }

  // Moves time forward in steps, waking each sleeper at its deadline and
  // letting it run before continuing, so new sleeps see the advanced time.
  asio::awaitable<void> adjust(Duration by);

 private:
  struct Waiter {
    TimePoint deadline;
    std::shared_ptr<asio::steady_timer> timer;
    bool fired = false;
  };

  asio::awaitable<void> sleep(Duration duration);

  asio::any_io_executor executor_;
  TimePoint now_{};
  std::vector<std::shared_ptr<Waiter>> waiters_;
};

}  // namespace lazycode::util
