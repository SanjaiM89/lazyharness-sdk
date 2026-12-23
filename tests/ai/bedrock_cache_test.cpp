#include <catch2/catch_test_macros.hpp>

#include <string>

#include "ai/protocols/utils/bedrock_cache.hpp"

using namespace lazycode::ai::protocols::utils;
using lazycode::ai::schema::CacheHint;

TEST_CASE("bedrock cache blocks respect support, ttl and the budget", "[ai-bedrock-cache]") {
  bedrock_cache::Breakpoints breakpoints;
  breakpoints.supported = true;
  breakpoints.ttl1h = false;
  breakpoints.remaining = 1;

  REQUIRE(!bedrock_cache::block(breakpoints, std::nullopt).has_value());
  REQUIRE(!bedrock_cache::block(breakpoints, CacheHint{"ephemeral", std::string("1h")})->cachePoint.ttl.has_value());
  REQUIRE(breakpoints.remaining == 0);
  REQUIRE(!bedrock_cache::block(breakpoints, CacheHint{"ephemeral", std::string("5m")}).has_value());

  bedrock_cache::Breakpoints unsupported;
  REQUIRE(!bedrock_cache::block(unsupported, CacheHint{"ephemeral", std::string("5m")}).has_value());

  bedrock_cache::Breakpoints supported;
  supported.supported = true;
  supported.ttl1h = true;
  supported.remaining = 4;
  REQUIRE(bedrock_cache::block(supported, CacheHint{"ephemeral", std::string("1h")})->cachePoint.ttl == "1h");
  REQUIRE(bedrock_cache::block(supported, CacheHint{"ephemeral", std::string("5m")})->cachePoint.ttl == "5m");
  REQUIRE(bedrock_cache::BEDROCK_BREAKPOINT_CAP == 4);
}
