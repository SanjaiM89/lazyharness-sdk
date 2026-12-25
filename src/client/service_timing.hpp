#pragma once

#include <cstdint>
#include <functional>
#include <map>

#include "client/service.hpp"

namespace lazycode::client::service {

struct EnsureTiming {
  int64_t pollInterval = 25;
  int64_t requestTimeout = 2'000;
  int64_t spawnDelay = 5'000;
  int64_t maxSpawnDelay = 30'000;
  int64_t promiseTimeout = 120'000;
  int64_t stopPollInterval = 50;
  int64_t stopPollAttempts = 0;

  bool operator==(const EnsureTiming &) const = default;
};

inline constexpr int64_t stopPollInterval = 50;

inline const EnsureTiming defaultEnsureTiming{
    25,
    2'000,
    5'000,
    30'000,
    120'000,
    stopPollInterval,
    (shutdownDeadline + shutdownLogFlush + stopPollInterval - 1) / stopPollInterval,
};

// Upstream keeps per-options overrides in a WeakMap. C++ callers pass their
// options object's address and get the default when no override was recorded.
EnsureTiming ensureTiming(const void *options);
void withEnsureTiming(const void *options, const EnsureTiming &overrides);

}  // namespace lazycode::client::service
