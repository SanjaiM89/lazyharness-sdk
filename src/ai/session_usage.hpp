#pragma once

#include <optional>
#include <vector>

#include "ai/schema/events.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/token_usage.hpp"

namespace lazycode::ai::session_usage {

using Tokens = lazycode::schema::token_usage::Info;

struct Recorded {
  Tokens tokens;
  lazycode::schema::money::USD cost = lazycode::schema::money::USDZero;

  bool operator==(const Recorded &) const = default;
};

// Provider-reported usage converted into the public token breakdown.
Tokens tokens(const std::optional<lazycode::ai::schema::Usage> &usage);

// Catalog pricing fallback for endpoints that don't report what they charged.
lazycode::schema::money::USD calculateCost(const std::vector<lazycode::schema::model::Cost> &costs, const Tokens &usage,
                                           std::optional<double> contextTokens = std::nullopt);

Recorded record(const std::optional<lazycode::ai::schema::Usage> &usage,
                const std::vector<lazycode::schema::model::Cost> &costs);

Recorded add(const Recorded &a, const Recorded &b);

}  // namespace lazycode::ai::session_usage
