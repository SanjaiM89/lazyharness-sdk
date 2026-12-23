#include "ai/protocols/utils/bedrock_cache.hpp"

#include <algorithm>
#include <variant>
#include <vector>

namespace lazycode::ai::protocols::utils::bedrock_cache {

std::optional<CachePointBlock> block(Breakpoints &breakpoints,
                                     const std::optional<lazycode::ai::schema::CacheHint> &cache) {
  if (!breakpoints.supported || !cache.has_value()) return std::nullopt;
  if (!cache::take(breakpoints)) return std::nullopt;
  // Older Claude releases cache for five minutes only, so a one-hour request
  // falls back to the default.
  std::optional<lazycode::ai::schema::CacheTTL> ttl = cache->ttl;
  if (ttl == "1h" && !breakpoints.ttl1h) ttl = std::nullopt;
  return CachePointBlock{CachePointBlock::Point{"default", ttl}};
}

}  // namespace lazycode::ai::protocols::utils::bedrock_cache
