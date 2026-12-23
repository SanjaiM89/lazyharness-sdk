#include <catch2/catch_test_macros.hpp>

#include "ai/protocols/shared.hpp"
#include "ai/schema/events.hpp"

using namespace lazycode::ai::protocols::shared;
using namespace lazycode::ai::schema;

TEST_CASE("subtractTokens clamps non-sensical breakdowns to zero", "[shared]") {
  REQUIRE(subtractTokens(5, 3) == 2);
  REQUIRE(subtractTokens(5, 10) == 0);
  REQUIRE(subtractTokens(5, std::nullopt) == 5);
  REQUIRE_FALSE(subtractTokens(std::nullopt, 3).has_value());
  REQUIRE_FALSE(subtractTokens(std::nullopt, std::nullopt).has_value());
}

TEST_CASE("sumTokens returns undefined only when every input is undefined", "[shared]") {
  REQUIRE(sumTokens({1, 2, 3}) == 6);
  REQUIRE(sumTokens({1, std::nullopt, 3}) == 4);
  REQUIRE_FALSE(sumTokens({std::nullopt, std::nullopt, std::nullopt}).has_value());
  REQUIRE_FALSE(sumTokens({}).has_value());
}

TEST_CASE("visibleOutputTokens clamps reasoning > output to zero", "[shared]") {
  Usage usage;
  usage.outputTokens = 10;
  usage.reasoningTokens = 4;
  REQUIRE(Usage::visibleOutputTokens(usage) == 6);
  usage.reasoningTokens = std::nullopt;
  REQUIRE(Usage::visibleOutputTokens(usage) == 10);
  usage.reasoningTokens = 10;
  usage.outputTokens = 4;
  REQUIRE(Usage::visibleOutputTokens(usage) == 0);
  REQUIRE(Usage::visibleOutputTokens(Usage{}) == 0);
}

TEST_CASE("totalTokens honors provider totals", "[shared]") {
  REQUIRE(totalTokens(2, 3, 9) == 9);
  REQUIRE(totalTokens(2, 3, std::nullopt) == 5);
  REQUIRE(totalTokens(2, std::nullopt, std::nullopt) == 2);
  REQUIRE_FALSE(totalTokens(std::nullopt, std::nullopt, std::nullopt).has_value());
}

TEST_CASE("fitThinkingBudget caps at half the output limit", "[shared]") {
  REQUIRE(fitThinkingBudget(100, std::nullopt) == 100);
  REQUIRE(fitThinkingBudget(100, 1000) == 100);
  REQUIRE(fitThinkingBudget(800, 1000) == 500);
  REQUIRE(fitThinkingBudget(-1, 1000) == -1);
  REQUIRE(fitThinkingBudget(900, 1000, 10) == 500);
}

TEST_CASE("system updates are wrapped and escaped", "[shared]") {
  REQUIRE(wrapSystemUpdate({"a < b", "c & d"}) == "<system-update>\na &lt; b\nc &amp; d\n</system-update>");
}

TEST_CASE("parseToolInput treats empty input as an empty object", "[shared]") {
  const auto empty = parseToolInput("openai-chat", "read", "");
  REQUIRE(empty.hasValue());
  REQUIRE(empty.value() == lazycode::schema::Json::object());
  REQUIRE_FALSE(parseToolInput("openai-chat", "read", "{").hasValue());
  const auto broken = parseToolInput("openai-chat", "read", "{");
  REQUIRE(broken.error().message() == "Invalid JSON input for openai-chat tool call read");
}

TEST_CASE("reportedBilling reads provider charges", "[shared]") {
  const auto direct = reportedBilling(lazycode::schema::Json{{"cost", 0.25}}, {});
  REQUIRE(direct.has_value());
  REQUIRE(direct->usd == 0.25);
  REQUIRE(direct->source == Usage::Cost::Source::provider);

  const auto copilot = reportedBilling(lazycode::schema::Json::object(),
                                       {lazycode::schema::Json{{"copilot_usage", {{"total_nano_aiu", 2000000000}}}}});
  REQUIRE(copilot.has_value());
  REQUIRE(copilot->usd == 0.02);
}
