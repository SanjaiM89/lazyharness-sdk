#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <vector>

#include "ai/schema/events.hpp"
#include "ai/session_usage.hpp"
#include "schema/model.hpp"
#include "schema/money.hpp"
#include "schema/token_usage.hpp"

namespace {

using lazycode::ai::schema::Usage;
using lazycode::ai::session_usage::Recorded;
using lazycode::schema::money::USD;
using lazycode::schema::money::USDPerMillionTokens;
using lazycode::schema::token_usage::Info;

std::vector<lazycode::schema::model::Cost> standardCosts() {
  lazycode::schema::model::Cost cost;
  cost.input = USDPerMillionTokens(1);
  cost.output = USDPerMillionTokens(2);
  cost.cache.read = 0;
  cost.cache.write = 0;
  return {cost};
}

}  // namespace

TEST_CASE("prices the tokens from the catalog when the endpoint reports no cost", "[session-usage]") {
  Usage usage;
  usage.nonCachedInputTokens = 1'000'000;
  const auto recorded = lazycode::ai::session_usage::record(usage, standardCosts());
  REQUIRE(recorded.cost == USD(1));
}

TEST_CASE("keeps a reported zero cost, as for a request a subscription covered", "[session-usage]") {
  Usage usage;
  usage.nonCachedInputTokens = 1'000'000;
  Usage::Cost reported;
  reported.usd = 0;
  reported.source = Usage::Cost::Source::provider;
  usage.cost = reported;
  const auto recorded = lazycode::ai::session_usage::record(usage, standardCosts());
  const Recorded expected{Info{1'000'000, 0, 0, {0, 0}}, 0};
  REQUIRE(recorded == expected);
}

TEST_CASE("records billed-accurate cost while storing context-sized tokens for fallback, compaction, and raw_prompt_token",
          "[session-usage]") {
  std::vector<lazycode::schema::model::Cost> tiered;
  {
    lazycode::schema::model::Cost cost;
    cost.input = 3;
    cost.output = 15;
    cost.cache.read = 0.3;
    cost.cache.write = 3.75;
    tiered.push_back(cost);
  }
  {
    lazycode::schema::model::Cost cost;
    cost.tier = lazycode::schema::model::CostTier{200'000};
    cost.input = 6;
    cost.output = 22.5;
    cost.cache.read = 0.6;
    cost.cache.write = 7.5;
    tiered.push_back(cost);
  }

  Usage fallbackUsage;
  fallbackUsage.nonCachedInputTokens = 40'000;
  fallbackUsage.cacheReadInputTokens = 200'000;
  fallbackUsage.outputTokens = 1'000;
  fallbackUsage.contextTokens = 120'000;
  const auto fallback = lazycode::ai::session_usage::record(fallbackUsage, tiered);
  REQUIRE(fallback.tokens == Info{20'000, 1'000, 0, {100'000, 0}});
  REQUIRE(fallback.cost == Catch::Approx(0.195).epsilon(1e-10));

  Usage googleUsage;
  googleUsage.nonCachedInputTokens = 10'000;
  googleUsage.cacheReadInputTokens = 50'000;
  googleUsage.outputTokens = 1'000;
  googleUsage.contextTokens = 250'000;
  const auto google = lazycode::ai::session_usage::record(googleUsage, tiered);
  REQUIRE(google.tokens == Info{200'000, 1'000, 0, {50'000, 0}});
  REQUIRE(google.cost == Catch::Approx(0.1125).margin(1e-10));

  Usage longUsage;
  longUsage.nonCachedInputTokens = 40'000;
  longUsage.cacheReadInputTokens = 200'000;
  longUsage.outputTokens = 1'000;
  const auto longContext = lazycode::ai::session_usage::record(longUsage, tiered);
  REQUIRE(longContext.tokens == Info{40'000, 1'000, 0, {200'000, 0}});
  REQUIRE(longContext.cost == Catch::Approx(0.3825).margin(1e-10));
}
