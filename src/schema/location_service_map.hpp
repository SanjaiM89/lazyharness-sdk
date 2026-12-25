#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include "schema/location.hpp"
#include "util/result.hpp"

namespace lazycode::schema::location_service_map {

// Normalizes equivalent placements before they become resource-cache keys.
// `win32Host` models `process.platform === "win32"`; directories starting with
// "/" keep POSIX semantics even on a Windows host.
location::Ref canonical(const location::Ref &ref, bool win32Host);

// Uses the host platform, like upstream's `process.platform` check.
location::Ref canonical(const location::Ref &ref);

// Boots every replacement, returning the first failure only after all builds
// settle. `logInfo` runs with the build count when every build succeeds,
// modeling `Effect.logInfo("location services reloaded", { count })`.
template <class E>
Result<void, E> settle(const std::vector<std::function<Result<void, E>()>> &builds,
                       const std::function<void(std::size_t)> &logInfo = {}) {
  std::optional<E> failure;
  for (const auto &build : builds) {
    Result<void, E> result = build();
    if (!result.hasValue() && !failure) failure.emplace(std::move(result.error()));
  }
  if (failure) return Result<void, E>::err(std::move(*failure));
  if (logInfo) logInfo(builds.size());
  return Result<void, E>::ok();
}

}  // namespace lazycode::schema::location_service_map
