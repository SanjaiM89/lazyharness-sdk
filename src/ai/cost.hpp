#pragma once

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <variant>

#include "ai/schema/events.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::cost {

// What a request ran with, by models.dev condition key. A rule naming a key
// with no fact here is skipped.
using Fact = std::variant<std::string, double, bool>;
using Facts = std::map<std::string, Fact>;

// The USD a call cost by models.dev v2 pricing: matching overrides merge over
// each side's prices in order, then every matching multiplier scales them.
// Prices are per million tokens or characters, and per unit otherwise.
double estimateCost(const schema::Cost &cost, const schema::Usage &usage, const Facts &facts);

// The facts a finished call ran with: its context size and date, and the
// service tier its body asked for.
Facts costFacts(const schema::Usage &usage, const lazycode::schema::Json &body,
                std::chrono::system_clock::time_point now = std::chrono::system_clock::now(),
                const std::optional<std::string> &cacheTTL = std::nullopt);

}  // namespace lazycode::ai::cost
