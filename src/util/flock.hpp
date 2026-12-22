#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <stop_token>
#include <string>

namespace lazycode::util::flock {

struct FlockGlobal {
  std::string state;
};

// Process-wide root for lock files. Must be set before acquiring a lock
// without an explicit directory.
void setGlobal(const FlockGlobal &global);

// Thrown when a wait is cancelled through its stop token.
struct AbortError : std::runtime_error {
  AbortError();
};

struct WaitEvent {
  std::string key;
  int attempt;
  double delay;
  double waited;
};

using Wait = std::function<void(const WaitEvent &)>;

struct Options {
  std::optional<std::string> dir;
  std::stop_token signal;
  std::optional<double> staleMs;
  std::optional<double> timeoutMs;
  std::optional<double> baseDelayMs;
  std::optional<double> maxDelayMs;
  Wait onWait;
};

// An acquired lock. Releasing validates ownership; dropping the lease stops
// the heartbeat but leaves the lock to go stale, like upstream's Lease without
// its dispose call.
class Lease {
 public:
  Lease() = default;
  Lease(Lease &&other) noexcept;
  Lease &operator=(Lease &&other) noexcept;
  Lease(const Lease &) = delete;
  Lease &operator=(const Lease &) = delete;
  ~Lease();

  void release();
  void startHeartbeat(std::optional<double> intervalMs = std::nullopt);

 private:
  friend Lease acquire(const std::string &key, const Options &options);
  struct State;
  explicit Lease(std::shared_ptr<State> state);
  std::shared_ptr<State> state_;
};

Lease acquire(const std::string &key, const Options &options = {});

// Acquires, runs body, and releases even when body throws.
template <class Body>
auto withLock(const std::string &key, Body &&body, const Options &options = {}) {
  Lease lease = acquire(key, options);
  try {
    auto result = body();
    lease.release();
    return result;
  } catch (...) {
    lease.release();
    throw;
  }
}

}  // namespace lazycode::util::flock
