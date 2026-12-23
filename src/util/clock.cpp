#include "util/clock.hpp"

#include <algorithm>
#include <chrono>
#include <memory>
#include <optional>
#include <system_error>

namespace lazycode::util {

Clock systemClock(asio::any_io_executor executor) {
  return Clock{
      .now = [] { return std::chrono::steady_clock::now(); },
      .sleep = [executor = std::move(executor)](Duration duration) -> asio::awaitable<void> {
        asio::steady_timer timer(executor);
        timer.expires_after(std::chrono::duration_cast<std::chrono::steady_clock::duration>(duration));
        std::error_code ignored;
        co_await timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
      },
  };
}

Clock ManualClock::clock() {
  const auto self = shared_from_this();
  return Clock{
      .now = [self] { return self->now_; },
      .sleep = [self](Duration duration) -> asio::awaitable<void> { co_await self->sleep(duration); },
  };
}

asio::awaitable<void> ManualClock::sleep(Duration duration) {
  const auto self = shared_from_this();
  auto waiter = std::make_shared<Waiter>();
  waiter->deadline = now_ + std::chrono::duration_cast<TimePoint::duration>(duration);
  waiter->timer = std::make_shared<asio::steady_timer>(executor_);
  waiter->timer->expires_at(TimePoint::max());
  waiters_.push_back(waiter);
  std::error_code ignored;
  co_await waiter->timer->async_wait(asio::redirect_error(asio::use_awaitable, ignored));
  const auto &waiters = self->waiters_;
  const auto found = std::find(waiters.begin(), waiters.end(), waiter);
  if (found != waiters.end()) self->waiters_.erase(found);
}

asio::awaitable<void> ManualClock::adjust(Duration by) {
  const auto self = shared_from_this();
  const TimePoint target = now_ + std::chrono::duration_cast<TimePoint::duration>(by);
  while (true) {
    std::optional<TimePoint> earliest;
    for (const auto &waiter : self->waiters_) {
      if (waiter->fired) continue;
      if (!earliest || waiter->deadline < *earliest) earliest = waiter->deadline;
    }
    if (!earliest || *earliest > target) break;
    self->now_ = std::max(self->now_, *earliest);
    for (const auto &waiter : self->waiters_) {
      if (waiter->fired || waiter->deadline > self->now_) continue;
      waiter->fired = true;
      // Changing the expiry cancels the pending wait; the sleeper treats any
      // completion as the deadline arriving.
      waiter->timer->expires_at(TimePoint::min());
    }
    co_await asio::post(self->executor_, asio::use_awaitable);
  }
  self->now_ = target;
  co_await asio::post(self->executor_, asio::use_awaitable);
}

}  // namespace lazycode::util
