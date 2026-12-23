#include <catch2/catch_test_macros.hpp>

#include "ai/protocols/utils/cache.hpp"

using namespace lazycode::ai::protocols::utils::cache;
using lazycode::ai::schema::CacheHint;

TEST_CASE("cache breakpoints spend then drop", "[ai-cache]") {
  Breakpoints breakpoints = newBreakpoints();
  REQUIRE(breakpoints.remaining == MAX_BREAKPOINTS);
  for (int index = 0; index < MAX_BREAKPOINTS; index++) REQUIRE(take(breakpoints));
  REQUIRE(breakpoints.remaining == 0);
  REQUIRE(!take(breakpoints));
  REQUIRE(breakpoints.dropped == 1);
  REQUIRE(!warnDropped(newBreakpoints(), "p", 4).has_value());
  REQUIRE(warnDropped(breakpoints, "openai", 4).value().find("dropped 1 cache breakpoint") != std::string::npos);
}

TEST_CASE("cache control markers carry the hint's lifetime", "[ai-cache]") {
  CacheControlBudget budget;
  REQUIRE(!budget(std::nullopt).has_value());
  const auto marker = budget(CacheHint{"ephemeral", std::string("5m")});
  REQUIRE(marker);
  REQUIRE(marker->type == "ephemeral");
  REQUIRE(marker->ttl == "5m");
  REQUIRE(budget.breakpoints().remaining == MAX_BREAKPOINTS - 1);

  REQUIRE(!openAIRequestTTL(std::nullopt).contains("prompt_cache_retention"));
  REQUIRE(openAIRequestTTL(std::string("24h"))["prompt_cache_retention"] == "24h");
  REQUIRE(openAIRequestTTL(std::string("1h"))["prompt_cache_options"]["ttl"] == "1h");
}
