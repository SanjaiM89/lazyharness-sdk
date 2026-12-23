#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "ai/protocols/utils/claude_model.hpp"

using namespace lazycode::ai::protocols::utils::claude_model;

TEST_CASE("claude versions ignore gateway namespaces and snapshot dates", "[ai-claude-model]") {
  REQUIRE(claudeVersion("claude-sonnet-4-5") == Version{"sonnet", 4, 5});
  REQUIRE(claudeVersion("CLAUDE-OPUS-4") == Version{"opus", 4, 0});
  REQUIRE(claudeVersion("~anthropic/claude-haiku-3-7") == Version{"haiku", 3, 7});
  REQUIRE(claudeVersion("claude-sonnet-4-5@20250929") == Version{"sonnet", 4, 5});
  REQUIRE(claudeVersion("claude-sonnet-4@20250929") == Version{"sonnet", 4, 0});
  REQUIRE(!claudeVersion("claude-sonnet-latest"));
  REQUIRE(!claudeVersion("gpt-4o"));
}

TEST_CASE("claude version thresholds compare major then minor", "[ai-claude-model]") {
  REQUIRE(claudeAtLeast("claude-sonnet-4-5", 4, 5));
  REQUIRE(claudeAtLeast("claude-sonnet-4-5", 4));
  REQUIRE(!claudeAtLeast("claude-sonnet-4-5", 5));
  REQUIRE(claudeAtLeast("claude-opus-5", 5, 0));
  REQUIRE(claudeAtLeast("claude-opus-5-1", 5, 1));
  REQUIRE(!claudeAtLeast("claude-opus-5-1", 5, 2));
  REQUIRE(!claudeAtLeast("gpt-4o", 1));
}
