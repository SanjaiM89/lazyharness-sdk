#include "ai/protocols/utils/cache.hpp"

#include <memory>
#include <string>

namespace lazycode::ai::protocols::utils::cache {

Breakpoints newBreakpoints(int cap) { return Breakpoints{cap, 0}; }

bool take(Breakpoints &breakpoints) {
  if (breakpoints.remaining <= 0) {
    breakpoints.dropped += 1;
    return false;
  }
  breakpoints.remaining -= 1;
  return true;
}

std::optional<std::string> warnDropped(const Breakpoints &breakpoints, const std::string &protocol, int cap) {
  if (breakpoints.dropped == 0) return std::nullopt;
  return protocol + ": dropped " + std::to_string(breakpoints.dropped) +
         " cache breakpoint(s); the API allows at most " + std::to_string(cap) + " per request.";
}

std::optional<CacheControl> CacheControlBudget::operator()(
    const std::optional<lazycode::ai::schema::CacheHint> &cache) {
  if (!cache.has_value() || !take(breakpoints_)) return std::nullopt;
  return CacheControl{"ephemeral", cache->ttl};
}

CacheControlFn cacheControl() {
  auto budget = std::make_shared<CacheControlBudget>();
  return [budget](const std::optional<lazycode::ai::schema::CacheHint> &cache) { return (*budget)(cache); };
}

lazycode::schema::Json openAIRequestTTL(const std::optional<lazycode::ai::schema::CacheTTL> &ttl) {
  lazycode::schema::Json out = lazycode::schema::Json::object();
  if (!ttl) return out;
  if (*ttl == "24h") {
    out["prompt_cache_retention"] = *ttl;
    return out;
  }
  out["prompt_cache_options"] = lazycode::schema::Json{{"ttl", *ttl}};
  return out;
}

}  // namespace lazycode::ai::protocols::utils::cache
