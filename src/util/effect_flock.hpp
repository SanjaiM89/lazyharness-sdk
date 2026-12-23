#pragma once

#include <optional>
#include <stdexcept>
#include <string>
#include <stop_token>
#include <utility>

#include "util/flock.hpp"

namespace lazycode::util::effect_flock {

// The Effect service's typed error channel, expressed as exceptions:
// LockTimeoutError when the retry budget expires, LockCompromisedError when
// the lock metadata no longer matches this owner.

struct LockTimeoutError : std::runtime_error {
  explicit LockTimeoutError(const std::string &key)
      : std::runtime_error("Timed out waiting for lock: " + key), key(key) {}
  std::string key;
};

struct LockCompromisedError : std::runtime_error {
  explicit LockCompromisedError(const std::string &detail) : std::runtime_error(detail), detail(detail) {}
  std::string detail;
};

struct Options {
  std::optional<double> staleMs;
  std::optional<double> timeoutMs;
  std::stop_token signal;
};

// An owned lock. Releasing validates ownership and maps failures onto the
// typed errors above; dropping it leaves the lock to go stale.
class Lock {
 public:
  Lock() = default;
  explicit Lock(flock::Lease lease) : lease_(std::move(lease)) {}
  Lock(Lock &&) noexcept = default;
  Lock &operator=(Lock &&) noexcept = default;
  Lock(const Lock &) = delete;
  Lock &operator=(const Lock &) = delete;

  void release();
  void startHeartbeat(std::optional<double> intervalMs = std::nullopt) { lease_.startHeartbeat(intervalMs); }

 private:
  flock::Lease lease_;
};

Lock acquire(const std::string &key, const std::optional<std::string> &dir = std::nullopt,
             const Options &options = {});

// Acquires, runs body, and releases even when body throws.
template <class Body>
auto withLock(const std::string &key, Body &&body, const std::optional<std::string> &dir = std::nullopt,
              const Options &options = {}) {
  Lock lock = acquire(key, dir, options);
  try {
    auto result = body();
    lock.release();
    return result;
  } catch (...) {
    try {
      lock.release();
    } catch (...) {
      // Keep the body's failure; a release problem is secondary.
    }
    throw;
  }
}

}  // namespace lazycode::util::effect_flock
