#pragma once

#include <asio.hpp>

#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

#include "util/result.hpp"

namespace lazycode::util::keyed_mutex {

// An in-memory mutex with one lock per key. Effects with the same key queue
// behind each other, while different keys run independently. Entries are
// removed as soon as no holder or waiter remains.
class KeyedMutex {
 public:
  struct Waiter {
    explicit Waiter(const asio::any_io_executor &executor) : timer(executor) {
      timer.expires_at(asio::steady_timer::time_point::max());
    }

    asio::steady_timer timer;
    bool granted = false;
    bool cancelled = false;
  };

  KeyedMutex() : state_(std::make_shared<State>()) {}

  std::size_t size() const;

  template <class Fn>
  auto withLock(std::string key, Fn operation)
      -> asio::awaitable<typename decltype(std::declval<Fn &>()())::value_type> {
    using Outcome = typename decltype(std::declval<Fn &>()())::value_type;
    const auto executor = co_await asio::this_coro::executor;
    auto waiter = std::make_shared<Waiter>(executor);
    if (!acquire(key, waiter)) {
      const auto cancellation = co_await asio::this_coro::cancellation_state;
      if (cancellation.slot().is_connected()) {
        const auto state = state_;
        cancellation.slot().assign([state, key, waiter](asio::cancellation_type_t) {
          if (cancelWaiter(*state, key, waiter)) {
            asio::post(waiter->timer.get_executor(), [waiter] { waiter->timer.cancel(); });
          }
        });
      }
      std::error_code ignored;
      co_await waiter->timer.async_wait(asio::redirect_error(asio::use_awaitable, ignored));
      if (cancellation.slot().is_connected()) cancellation.slot().clear();
      bool interrupted = false;
      {
        std::lock_guard<std::mutex> lock(state_->mutex);
        interrupted = waiter->cancelled;
      }
      if (interrupted) throw asio::system_error(asio::error::operation_aborted);
    }
    try {
      Outcome outcome = co_await operation();
      release(key);
      co_return outcome;
    } catch (...) {
      release(key);
      throw;
    }
  }

 private:
  struct Entry {
    bool held = false;
    std::size_t users = 0;
    std::deque<std::shared_ptr<Waiter>> waiters;
  };

  struct State {
    mutable std::mutex mutex;
    std::map<std::string, Entry> locks;
  };

  bool acquire(const std::string &key, const std::shared_ptr<Waiter> &waiter);
  void release(const std::string &key);
  static bool cancelWaiter(State &state, const std::string &key, const std::shared_ptr<Waiter> &waiter);

  std::shared_ptr<State> state_;
};

}  // namespace lazycode::util::keyed_mutex
