#include <catch2/catch_test_macros.hpp>

#include "ai/protocols/shared.hpp"
#include "ai/schema/events.hpp"
#include "util/js_text.hpp"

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

namespace {

lazycode::ai::model::Model modelWithCache(
    std::optional<std::variant<bool, lazycode::ai::schema::Capabilities::Cache>> cache) {
  lazycode::ai::api::LanguageApi value;
  value.name = "chat-completions";
  lazycode::ai::model::Model out;
  out.kind = lazycode::ai::api::Kind::language;
  out.id = "m";
  out.provider = "p";
  out.language = lazycode::ai::model::LanguageFields{.api = value};
  if (cache) out.language->capabilities = lazycode::ai::schema::Capabilities{.cache = cache};
  return out;
}

}  // namespace

TEST_CASE("prompt cache keys follow affinity and the 64-code-point limit", "[shared]") {
  using namespace lazycode::ai;
  const auto withCache = [](std::optional<bool> affinity) {
    schema::Capabilities::Cache cache;
    cache.affinity = affinity;
    route::Request request;
    request.model = modelWithCache(std::variant<bool, schema::Capabilities::Cache>(cache));
    return request;
  };

  // No cache facts: affinity is left to the protocol, and the key is sent.
  route::Request plain;
  plain.model = modelWithCache(std::nullopt);
  plain.affinity = std::string("session-1");
  REQUIRE(!acceptsAffinity(plain.model).has_value());
  REQUIRE(sendsPromptCacheKey(plain));
  REQUIRE(promptCacheKey(plain) == std::optional<std::string>("session-1"));
  route::Request noAffinity;
  noAffinity.model = plain.model;
  REQUIRE(!promptCacheKey(noAffinity).has_value());

  // A model that rejects the field sends no key.
  REQUIRE(acceptsAffinity(withCache(false).model) == std::optional<bool>(false));
  REQUIRE(!sendsPromptCacheKey(withCache(false)));

  // An explicit object form with affinity.
  REQUIRE(acceptsAffinity(withCache(true).model) == std::optional<bool>(true));
  REQUIRE(sendsPromptCacheKey(withCache(true)));

  // A `none` policy disables the body key but not the header-based affinity.
  auto none = withCache(true);
  none.cache = schema::CachePolicy(std::string("none"));
  REQUIRE(!sendsPromptCacheKey(none));

  const std::string longKey = [] {
    std::string out;
    for (int index = 0; index < 70; ++index) out += "é";
    return out;
  }();
  auto clamped = plain;
  clamped.affinity = longKey;
  const auto key = promptCacheKey(clamped);
  REQUIRE(key.has_value());
  REQUIRE(lazycode::util::jsLength(*key) == 64);
  REQUIRE(*key + std::string("éééééé") == longKey);

  auto exact = plain;
  exact.affinity = std::string(64, 'a');
  REQUIRE(promptCacheKey(exact) == std::optional<std::string>(std::string(64, 'a')));
}
