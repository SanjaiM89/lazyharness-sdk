#pragma once

#include <functional>
#include <optional>

#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::protocols::utils::cache {

// Shared counter and lifetime mapping for provider cache lowering.
struct Breakpoints {
  int remaining = 0;
  int dropped = 0;

  bool operator==(const Breakpoints &) const = default;
};

inline constexpr int MAX_BREAKPOINTS = 4;

Breakpoints newBreakpoints(int cap = MAX_BREAKPOINTS);

// Spends one breakpoint, or records it as dropped once the budget is gone.
bool take(Breakpoints &breakpoints);

// The warning to log when breakpoints were dropped, or nullopt when none
// were. Upstream returns an Effect that logs it.
std::optional<std::string> warnDropped(const Breakpoints &breakpoints, const std::string &protocol, int cap);

// A cache marker as a provider sends it.
struct CacheControl {
  std::string type = "ephemeral";
  std::optional<lazycode::ai::schema::CacheTTL> ttl;

  bool operator==(const CacheControl &) const = default;
};

// A per-request marker budget: each hint spends one breakpoint.
class CacheControlBudget {
 public:
  std::optional<CacheControl> operator()(const std::optional<lazycode::ai::schema::CacheHint> &cache);

  const Breakpoints &breakpoints() const { return breakpoints_; }

 private:
  Breakpoints breakpoints_ = newBreakpoints();
};

// A fresh four-breakpoint marker budget, as a function for one request.
using CacheControlFn =
    std::function<std::optional<CacheControl>(const std::optional<lazycode::ai::schema::CacheHint> &)>;
CacheControlFn cacheControl();

// OpenAI's request-level lifetime. `prompt_cache_retention` takes only "24h"
// (or "in_memory") and is the only control before GPT-5.6; every other
// lifetime goes to `prompt_cache_options.ttl`, which GPT-5.6+, Kimi and
// DeepInfra read.
lazycode::schema::Json openAIRequestTTL(const std::optional<lazycode::ai::schema::CacheTTL> &ttl);

}  // namespace lazycode::ai::protocols::utils::cache
