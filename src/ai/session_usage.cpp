#include "ai/session_usage.hpp"

#include <algorithm>
#include <cmath>

namespace lazycode::ai::session_usage {

namespace {

using lazycode::schema::money::USD;

double finite(double value) { return std::isfinite(value) ? value : 0; }

double safe(std::optional<double> value) { return std::max(0.0, finite(value.value_or(0))); }

Tokens contextSizedTokens(const Tokens &billed, std::optional<double> contextTokens) {
  const double prompt = billed.input + billed.cache.read + billed.cache.write;
  if (!contextTokens || *contextTokens == prompt) return billed;
  if (*contextTokens > prompt) {
    Tokens out = billed;
    out.input = billed.input + (*contextTokens - prompt);
    return out;
  }
  const double ratio = *contextTokens / prompt;
  const double read = std::round(billed.cache.read * ratio);
  const double write = std::min(*contextTokens - read, std::round(billed.cache.write * ratio));
  Tokens out = billed;
  out.input = std::max(0.0, *contextTokens - read - write);
  out.cache.read = read;
  out.cache.write = write;
  return out;
}

}  // namespace

Tokens tokens(const std::optional<lazycode::ai::schema::Usage> &usage) {
  Tokens out;
  if (!usage) return out;
  const auto &value = *usage;
  out.input = safe(value.nonCachedInputTokens);
  out.output = safe(lazycode::ai::schema::Usage::visibleOutputTokens(value));
  out.reasoning = safe(value.reasoningTokens);
  out.cache.read = safe(value.cacheReadInputTokens);
  out.cache.write = safe(value.cacheWriteInputTokens);
  return out;
}

USD calculateCost(const std::vector<lazycode::schema::model::Cost> &costs, const Tokens &usage,
                  std::optional<double> contextTokens) {
  const double context =
      contextTokens ? safe(contextTokens) : usage.input + usage.cache.read + usage.cache.write;
  const lazycode::schema::model::Cost *tier = nullptr;
  for (const auto &cost : costs) {
    if (!cost.tier || !(context > static_cast<double>(cost.tier->size))) continue;
    // `toSorted` keeps the first cost when two tiers have the same size.
    if (tier == nullptr || cost.tier->size > tier->tier->size) tier = &cost;
  }
  const lazycode::schema::model::Cost *cost = tier;
  if (cost == nullptr) {
    for (const auto &candidate : costs) {
      if (!candidate.tier) {
        cost = &candidate;
        break;
      }
    }
  }
  if (cost == nullptr) return lazycode::schema::money::USDZero;
  return (usage.input * finite(cost->input) +
          (usage.output + usage.reasoning) * finite(cost->output) +
          usage.cache.read * finite(cost->cache.read) +
          usage.cache.write * finite(cost->cache.write)) /
         1'000'000.0;
}

Recorded record(const std::optional<lazycode::ai::schema::Usage> &usage,
                const std::vector<lazycode::schema::model::Cost> &costs) {
  const Tokens billed = tokens(usage);
  const std::optional<double> contextTokens =
      usage && usage->contextTokens ? std::optional<double>(safe(usage->contextTokens)) : std::nullopt;
  Recorded out;
  out.tokens = contextSizedTokens(billed, contextTokens);
  // What an endpoint says it charged beats the catalog. A reported zero is
  // authoritative.
  if (usage && usage->cost && usage->cost->source == lazycode::ai::schema::Usage::Cost::Source::provider) {
    out.cost = usage->cost->usd;
  } else {
    out.cost = calculateCost(costs, billed, contextTokens);
  }
  return out;
}

Recorded add(const Recorded &a, const Recorded &b) {
  Recorded out;
  out.cost = a.cost + b.cost;
  out.tokens.input = a.tokens.input + b.tokens.input;
  out.tokens.output = a.tokens.output + b.tokens.output;
  out.tokens.reasoning = a.tokens.reasoning + b.tokens.reasoning;
  out.tokens.cache.read = a.tokens.cache.read + b.tokens.cache.read;
  out.tokens.cache.write = a.tokens.cache.write + b.tokens.cache.write;
  return out;
}

}  // namespace lazycode::ai::session_usage
