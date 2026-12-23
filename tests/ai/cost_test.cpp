#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "ai/cost.hpp"

namespace {

namespace ais = lazycode::ai::schema;
namespace cost = lazycode::ai::cost;
using Json = lazycode::schema::Json;

ais::InputPrices inputPrice(double price) {
  ais::InputPrices prices;
  prices.price = price;
  return prices;
}

ais::OutputPrices outputPrice(double price, std::optional<double> reasoning = std::nullopt) {
  ais::OutputPrices prices;
  prices.price = price;
  prices.reasoning = reasoning;
  return prices;
}

ais::Cost textCost(ais::InputPrices input, std::optional<ais::OutputPrices> output = std::nullopt) {
  ais::ModalityCost modality;
  modality.input = std::move(input);
  modality.output = std::move(output);
  ais::Cost result;
  result.text = std::move(modality);
  return result;
}

cost::Facts factsFor(const ais::Usage &usage) {
  cost::Facts facts;
  facts["serviceTier"] = std::string("priority");
  facts["batch"] = false;
  if (usage.inputTokens) facts["context"] = *usage.inputTokens;
  return facts;
}

}  // namespace

// Upstream's test.each table: each row is one section here.
TEST_CASE("estimateCost", "[cost]") {
  SECTION("an override with unset combinators") {
    ais::InputPrices input = inputPrice(2);
    // `all: undefined` disappears from the JSON record, like an unset key.
    input.overrides = Json::array({Json{{"when", {{"context", {{"gt", 1000}}}}}, {"price", 4}}});
    ais::Usage usage;
    usage.inputTokens = 2000;
    REQUIRE(cost::estimateCost(textCost(input), usage, factsFor(usage)) ==
            Catch::Approx((2000 * 4) / 1'000'000.0));
  }

  SECTION("per-token prices with cache reads, the first cache write lifetime and reasoning at the output price") {
    ais::InputPrices input = inputPrice(2);
    ais::CachePrices cache;
    cache.read = 0.2;
    cache.write = std::vector<std::pair<std::string, double>>{{"5m", 2.5}, {"1h", 4}};
    input.cache = cache;
    ais::Usage usage;
    usage.inputTokens = 1000;
    usage.nonCachedInputTokens = 600;
    usage.cacheReadInputTokens = 300;
    usage.cacheWriteInputTokens = 100;
    usage.outputTokens = 500;
    usage.reasoningTokens = 200;
    REQUIRE(cost::estimateCost(textCost(input, outputPrice(10)), usage, factsFor(usage)) ==
            Catch::Approx((600 * 2 + 300 * 0.2 + 100 * 2.5 + 500 * 10) / 1'000'000.0));
  }

  SECTION("an override whose context condition holds") {
    ais::InputPrices input = inputPrice(2);
    input.overrides = Json::array({Json{{"when", {{"context", {{"gt", 1000}}}}}, {"price", 4}}});
    ais::OutputPrices output = outputPrice(10);
    output.overrides = Json::array({Json{{"when", {{"context", {{"gt", 1000}}}}}, {"price", 15}}});
    ais::Usage usage;
    usage.inputTokens = 2000;
    usage.outputTokens = 100;
    REQUIRE(cost::estimateCost(textCost(input, output), usage, factsFor(usage)) ==
            Catch::Approx((2000 * 4 + 100 * 15) / 1'000'000.0));
  }

  SECTION("a matching multiplier on text, one naming an unknown condition skipped, web search per 1,000 unscaled") {
    ais::Cost model = textCost(inputPrice(2), outputPrice(10));
    model.webSearch = Json{{"price", 10}};
    model.multipliers = Json::array({
        Json{{"when", {{"serviceTier", {{"equals", "priority"}}}}}, {"factor", {{"text", 2}}}},
        Json{{"when", {{"not", {{"region", {{"equals", "global"}}}}}}}, {"factor", 1.1}},
    });
    ais::Usage usage;
    usage.inputTokens = 1000;
    usage.outputTokens = 100;
    usage.webSearches = 3;
    REQUIRE(cost::estimateCost(model, usage, factsFor(usage)) ==
            Catch::Approx(((1000 * 2 + 100 * 10) * 2) / 1'000'000.0 + (3 * 10) / 1000.0));
  }

  SECTION("per-image output and per-second audio input") {
    ais::Cost model;
    ais::ModalityCost image;
    image.output = outputPrice(0.04);
    image.output->unit = "image";
    model.image = image;
    ais::ModalityCost audio;
    audio.input = inputPrice(0.001);
    audio.input->unit = "second";
    model.audio = audio;

    ais::Usage usage;
    ais::ImageMeter images;
    images.images = 2;
    usage.image = ais::Usage::ImageUse{.output = images};
    ais::AudioMeter seconds;
    seconds.seconds = 30;
    usage.audio = ais::Usage::AudioUse{.input = seconds};
    REQUIRE(cost::estimateCost(model, usage, factsFor(usage)) == Catch::Approx(2 * 0.04 + 30 * 0.001));
  }

  SECTION("clamps negative fresh input, visible output, and media-subtracted tokens to zero") {
    ais::InputPrices input = inputPrice(10);
    ais::CachePrices cache;
    cache.read = 1;
    input.cache = cache;
    ais::Cost model = textCost(input, outputPrice(30, 5));
    ais::ModalityCost image;
    image.input = inputPrice(2);
    model.image = image;

    ais::Usage usage;
    usage.inputTokens = 100;
    usage.cacheReadInputTokens = 200;
    usage.outputTokens = 10;
    usage.reasoningTokens = 50;
    ais::ImageMeter tokens;
    tokens.tokens = 20;
    usage.image = ais::Usage::ImageUse{.input = tokens};
    REQUIRE(cost::estimateCost(model, usage, factsFor(usage)) ==
            Catch::Approx((200 * 1 + 50 * 5 + 20 * 2) / 1'000'000.0));
  }

  SECTION("clamps fresh input to zero when media input tokens exceed text input tokens") {
    ais::Cost model = textCost(inputPrice(10));
    ais::ModalityCost image;
    image.input = inputPrice(2);
    model.image = image;

    ais::Usage usage;
    usage.inputTokens = 100;
    ais::ImageMeter tokens;
    tokens.tokens = 200;
    usage.image = ais::Usage::ImageUse{.input = tokens};
    REQUIRE(cost::estimateCost(model, usage, factsFor(usage)) == Catch::Approx((200 * 2) / 1'000'000.0));
  }
}

// The upstream case runs this through a live request; the pricing decision it
// verifies is the cache-write lifetime, checked here directly.
TEST_CASE("prices cache writes of a 1h-cache request at the 1h write price", "[cost]") {
  ais::InputPrices input = inputPrice(3);
  ais::CachePrices cache;
  cache.read = 0.3;
  cache.write = std::vector<std::pair<std::string, double>>{{"5m", 3.75}, {"1h", 6}};
  input.cache = cache;
  ais::Cost model = textCost(input, outputPrice(15));

  ais::Usage usage;
  usage.cacheWriteInputTokens = 1'000'000;
  const auto facts =
      cost::costFacts(usage, Json::object(), std::chrono::system_clock::now(), std::string("1h"));
  REQUIRE(cost::estimateCost(model, usage, facts) == Catch::Approx(6).margin(1e-9));
}

TEST_CASE("cost facts name the context, date and service tier", "[cost]") {
  ais::Usage usage;
  usage.inputTokens = 7;
  const auto at = std::chrono::system_clock::from_time_t(1798036496);  // 2026-12-23T14:34:56Z
  const auto facts = cost::costFacts(usage, Json{{"service_tier", "priority"}}, at, std::string("5m"));
  REQUIRE(facts.at("context") == cost::Fact(7.0));
  REQUIRE(facts.at("serviceTier") == cost::Fact(std::string("priority")));
  REQUIRE(facts.at("cacheTTL") == cost::Fact(std::string("5m")));
  REQUIRE(facts.at("batch") == cost::Fact(false));
  REQUIRE(facts.at("date") == cost::Fact(std::string("2026-12-23")));
  REQUIRE(facts.at("utcDays") == cost::Fact(std::string("wed")));
  REQUIRE(facts.at("utcHours") == cost::Fact(std::string("14:34")));

  // A context size the usage reports explicitly wins; `speed: fast` is a tier.
  usage.contextTokens = 5;
  const auto explicitContext = cost::costFacts(usage, Json{{"speed", "fast"}}, at);
  REQUIRE(explicitContext.at("context") == cost::Fact(5.0));
  REQUIRE(explicitContext.at("serviceTier") == cost::Fact(std::string("fast")));
  REQUIRE(explicitContext.find("cacheTTL") == explicitContext.end());
}
