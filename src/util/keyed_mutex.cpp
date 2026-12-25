#include "util/keyed_mutex.hpp"

namespace lazycode::util::keyed_mutex {

std::size_t KeyedMutex::size() const {
  std::lock_guard<std::mutex> lock(state_->mutex);
  return state_->locks.size();
}

bool KeyedMutex::acquire(const std::string &key, const std::shared_ptr<Waiter> &waiter) {
  std::lock_guard<std::mutex> lock(state_->mutex);
  Entry &entry = state_->locks[key];
  entry.users++;
  if (!entry.held) {
    entry.held = true;
    return true;
  }
  entry.waiters.push_back(waiter);
  return false;
}

void KeyedMutex::release(const std::string &key) {
  std::shared_ptr<Waiter> next;
  {
    std::lock_guard<std::mutex> lock(state_->mutex);
    const auto found = state_->locks.find(key);
    if (found == state_->locks.end()) return;
    Entry &entry = found->second;
    entry.users--;
    if (!entry.waiters.empty()) {
      next = entry.waiters.front();
      entry.waiters.pop_front();
      next->granted = true;
    } else {
      entry.held = false;
      if (entry.users == 0) state_->locks.erase(found);
    }
  }
  if (next) {
    asio::post(next->timer.get_executor(), [next] { next->timer.cancel(); });
  }
}

bool KeyedMutex::cancelWaiter(State &state, const std::string &key, const std::shared_ptr<Waiter> &waiter) {
  std::lock_guard<std::mutex> lock(state.mutex);
  const auto found = state.locks.find(key);
  if (found == state.locks.end()) return false;
  Entry &entry = found->second;
  if (waiter->granted) return false;
  for (auto it = entry.waiters.begin(); it != entry.waiters.end(); ++it) {
    if (*it != waiter) continue;
    entry.waiters.erase(it);
    waiter->cancelled = true;
    entry.users--;
    if (!entry.held && entry.users == 0) state.locks.erase(found);
    return true;
  }
  return false;
}

}  // namespace lazycode::util::keyed_mutex
