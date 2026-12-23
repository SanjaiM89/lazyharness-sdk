#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include "ai/protocols/utils/cache.hpp"
#include "ai/schema/options.hpp"

namespace lazycode::ai::protocols::utils::bedrock_cache {

// Bedrock cache markers are positional: a cachePoint block goes right after
// the content the caller wants treated as a cacheable prefix.
struct CachePointBlock {
  struct Point {
    std::string type = "default";
    std::optional<lazycode::ai::schema::CacheTTL> ttl;

    bool operator==(const Point &) const = default;
  };

  Point cachePoint;

  bool operator==(const CachePointBlock &) const = default;
};

// Callers share the four-breakpoint budget across system, messages and tools.
inline constexpr int BEDROCK_BREAKPOINT_CAP = cache::MAX_BREAKPOINTS;

struct Breakpoints : cache::Breakpoints {
  bool supported = false;
  // Whether a one-hour cache lifetime is available.
  bool ttl1h = true;
};

// What Bedrock caching takes for a model, by its id and declared capabilities.
// Generic over the model type, which the port has not fixed yet.
template <class Model>
Breakpoints breakpoints(const Model &model) {
  static const std::vector<std::string> legacyClaude = {
      "anthropic.claude-instant", "anthropic.claude-v1", "anthropic.claude-v2", "anthropic.claude-3-",
  };
  // These legacy Claude releases support explicit caching, but only for five
  // minutes.
  static const std::vector<std::string> claude5m = {
      "anthropic.claude-3-5-sonnet-20241022-v2:0", "anthropic.claude-3-5-haiku-20241022-v1:0",
      "anthropic.claude-3-7-sonnet-20250219-v1:0",  "anthropic.claude-sonnet-4-20250514-v1:0",
      "anthropic.claude-opus-4-20250514-v1:0",      "anthropic.claude-opus-4-1-20250805-v1:0",
  };
  const auto contains = [&model](const std::vector<std::string> &ids) {
    return std::any_of(ids.begin(), ids.end(),
                       [&model](const std::string &id) { return model.id.find(id) != std::string::npos; });
  };
  // Substring matching also handles regional prefixes and model-bearing ARNs.
  const bool shortTtl = contains(claude5m);
  std::optional<std::vector<std::string>> declared;
  if (model.capabilities && model.capabilities->cache) {
    const auto &cache = *model.capabilities->cache;
    if (const auto *object = std::get_if<lazycode::ai::schema::Capabilities::Cache>(&cache)) {
      if (object->explicit_) {
        if (const auto *explicitCache = std::get_if<lazycode::ai::schema::Capabilities::CacheExplicit>(
                &*object->explicit_)) {
          declared = explicitCache->targets;
        }
      }
    }
  }
  Breakpoints out;
  out.remaining = BEDROCK_BREAKPOINT_CAP;
  out.dropped = 0;
  // Declared markers on tools, Anthropic's layout, opt opaque IDs such as
  // application inference profile ARNs in. Assume modern Claude releases
  // retain caching support; older generations need an explicit exception.
  // Other model families use implicit caching where available.
  const bool toolsDeclared =
      declared && std::find(declared->begin(), declared->end(), "tools") != declared->end();
  out.supported = toolsDeclared ||
                  (model.id.find("anthropic.claude-") != std::string::npos && (shortTtl || !contains(legacyClaude)));
  out.ttl1h = !shortTtl;
  return out;
}

std::optional<CachePointBlock> block(Breakpoints &breakpoints,
                                     const std::optional<lazycode::ai::schema::CacheHint> &cache);

}  // namespace lazycode::ai::protocols::utils::bedrock_cache
