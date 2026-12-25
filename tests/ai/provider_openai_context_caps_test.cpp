#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>

#include "ai/provider_openai_context_caps.hpp"

using namespace lazycode::ai::provider_plugin::openai_context_caps;
using lazycode::schema::model::Cost;
using lazycode::schema::model::CostCache;
using lazycode::schema::model::CostTier;
using lazycode::schema::model::Info;
using Limit = Info::Limit;

void checkLimit(const Limit &actual, const Limit &expected) {
  CHECK(actual.context == expected.context);
  CHECK(actual.input == expected.input);
  CHECK(actual.output == expected.output);
}

namespace {

Info model(const std::string &providerID, const std::string &id, const std::string &family, Limit limit) {
  Info out = lazycode::schema::model::defaultInfo(providerID, id);
  out.family = family;
  out.limit = limit;
  return out;
}

Cost baseCost() {
  return Cost{.tier = std::nullopt, .input = 2, .output = 10, .cache = CostCache{.read = 0.1, .write = 0}};
}

Cost tierCost(std::int64_t size, double input, std::optional<double> output = std::nullopt,
              std::optional<double> cacheRead = std::nullopt, std::optional<double> cacheWrite = std::nullopt) {
  Cost cost = baseCost();
  cost.tier = CostTier{.size = size};
  if (input >= 0) cost.input = input;
  if (output) cost.output = *output;
  if (cacheRead) cost.cache.read = *cacheRead;
  if (cacheWrite) cost.cache.write = *cacheWrite;
  return cost;
}

std::vector<Cost> fullCost() {
  return {
      baseCost(),
      tierCost(500'000, 6),
      tierCost(272'000, 4),
      tierCost(128'000, 1),
  };
}

const Limit full{1'050'000, 922'000, 128'000};

}  // namespace

TEST_CASE("openai context caps signed-in methods", "[openai-context-caps]") {
  CHECK(signedInMethod("chatgpt-browser"));
  CHECK(signedInMethod("chatgpt-headless"));
  CHECK(signedInMethod("chatgpt-token-sharing"));
  CHECK_FALSE(signedInMethod("api-key"));
}

TEST_CASE("openai context caps model version cap", "[openai-context-caps]") {
  CHECK(cap("gpt-5.5") == 272'000);
  CHECK(cap("gpt-5.6-sol") == 272'000);
  CHECK(cap("gpt-6-luna") == 272'000);
  CHECK(cap("gpt-6.1-sol") == 500'000);
  CHECK(cap("gpt-6.1-terra") == 500'000);
  CHECK(cap("gpt-6.2-sol") == 500'000);
  CHECK(cap("gpt-6.3-astra") == 272'000);
  CHECK(cap("gpt-6.2-astra") == 272'000);
  CHECK(cap("gpt-7") == 500'000);
  CHECK(cap("gpt-7-astra") == 272'000);
  CHECK(cap("o3") == 500'000);
}

TEST_CASE("openai context caps standardInput uses the first price increase", "[openai-context-caps]") {
  Info gpt = model("openai", "gpt-6.2-sol", "gpt-sol", full);
  gpt.cost = fullCost();
  CHECK(standardInput(gpt) == std::optional<std::int64_t>(272'000));

  Info plain = model("openai", "gpt-4.1", "gpt", full);
  plain.cost = {baseCost()};
  CHECK_FALSE(standardInput(plain).has_value());

  Info other = model("openrouter", "openai/gpt-4.1-mini", "other", full);
  other.cost = fullCost();
  CHECK(standardInput(other) == std::optional<std::int64_t>(272'000));

  Info notGpt = model("openrouter", "google/gemini-4-neon", "gemini", full);
  notGpt.cost = fullCost();
  CHECK_FALSE(standardInput(notGpt).has_value());
}

TEST_CASE("openai context caps oauth plan caps models and respects listed prices", "[openai-context-caps]") {
  Catalog catalog;
  auto add = [&](const std::string &provider, const std::string &id, const std::string &family, Limit limit,
                 std::vector<Cost> cost) {
    Info item = model(provider, id, family, limit);
    item.cost = std::move(cost);
    catalog.providers[provider][id] = std::move(item);
  };
  for (const auto &id : {"gpt-5.5", "gpt-5.6-sol", "gpt-6-luna", "gpt-6.1-sol", "gpt-6.1-terra", "gpt-6.2-sol",
                         "gpt-6.3-astra", "gpt-6.2-astra", "gpt-7", "gpt-7-astra"}) {
    add("openai", id, "", full, fullCost());
  }
  add("openai", "gpt-6.1-sol-fast", "", full, {});
  catalog.providers["openai"]["gpt-6.1-sol-fast"].modelID = "gpt-6.1-sol";
  add("openai", "gpt-4.1", "gpt", full, {baseCost()});
  add("openrouter", "openai/gpt-4.1-mini", "", full, {baseCost()});
  add("openrouter", "openai/gpt-6.2-sol", "", full, fullCost());
  add("azure", "deployment", "gpt-sol", full, {baseCost(), tierCost(300'000, -1, 15)});
  add("opencode", "gpt-6.3-astra", "", full, fullCost());
  add("openchat", "grok-4.6", "", full, fullCost());
  add("openai", "gpt-6.2-mini", "", Limit{400'000, 272'000, 128'000}, fullCost());

  applyPlugin(catalog, true);

  auto limit = [&](const std::string &provider, const std::string &id) {
    return catalog.providers.at(provider).at(id).limit;
  };
  const Limit legacy{400'000, 272'000, 128'000};
  const Limit current{628'000, 500'000, 128'000};
  checkLimit(limit("openrouter", "openai/gpt-6.2-sol"), legacy);
  checkLimit(limit("openai", "gpt-5.5"), legacy);
  checkLimit(limit("openai", "gpt-5.6-sol"), legacy);
  checkLimit(limit("openai", "gpt-6-luna"), legacy);
  checkLimit(limit("openai", "gpt-6.1-sol"), current);
  checkLimit(limit("openai", "gpt-6.1-sol-fast"), current);
  checkLimit(limit("openai", "gpt-6.1-terra"), current);
  checkLimit(limit("openai", "gpt-6.2-sol"), current);
  checkLimit(limit("openai", "gpt-6.3-astra"), legacy);
  checkLimit(limit("openrouter", "openai/gpt-4.1-mini"), full);
  checkLimit(limit("openai", "gpt-7"), current);
  checkLimit(limit("openai", "gpt-6.2-astra"), legacy);
  checkLimit(limit("openai", "gpt-7-astra"), legacy);
  checkLimit(limit("openai", "gpt-6.2-mini"), legacy);
}

TEST_CASE("openai context caps direct keys match Codex and respect third-party pricing", "[openai-context-caps]") {
  Catalog catalog;
  auto add = [&](const std::string &provider, const std::string &id, const std::string &family, Limit limit,
                 std::vector<Cost> cost) {
    Info item = model(provider, id, family, limit);
    item.cost = std::move(cost);
    catalog.providers[provider][id] = std::move(item);
  };
  for (const auto &id : {"gpt-5.5", "gpt-5.6-sol", "gpt-6-luna", "gpt-6.1-sol", "gpt-6.1-terra", "gpt-6.2-sol",
                         "gpt-6.3-astra", "gpt-7"}) {
    add("openai", id, "", full, fullCost());
  }
  add("openai", "gpt-4.1", "", full, {baseCost()});
  add("openrouter", "openai/gpt-4.1-mini", "", full, {baseCost()});
  add("openrouter", "openai/gpt-6.2-sol", "", full, fullCost());
  add("azure", "deployment", "gpt-sol", full, {baseCost(), tierCost(300'000, -1, 15)});
  add("opencode", "gpt-6.3-astra", "", full, fullCost());
  add("opencode", "grok-4.6", "", full, fullCost());
  add("openai", "gpt-6.1-sol-fast", "", full, {});
  catalog.providers["openai"]["gpt-6.1-sol-fast"].modelID = "gpt-6.1-sol";

  applyPlugin(catalog, false);

  auto limit = [&](const std::string &provider, const std::string &id) {
    return catalog.providers.at(provider).at(id).limit;
  };
  const Limit legacy{400'000, 272'000, 128'000};
  const Limit current{628'000, 500'000, 128'000};
  checkLimit(limit("openai", "gpt-6.3-astra"), legacy);
  checkLimit(limit("openai", "gpt-5.6-sol"), legacy);
  checkLimit(limit("openai", "gpt-4.1"), full);
  checkLimit(limit("openrouter", "openai/gpt-4.1-mini"), full);
  checkLimit(limit("openai", "gpt-6.2-sol"), current);
  checkLimit(limit("openai", "gpt-6.1-terra"), current);
  checkLimit(limit("openai", "gpt-6.1-sol"), current);
  checkLimit(limit("opencode", "gpt-6.3-astra"), legacy);
  checkLimit(limit("openrouter", "openai/gpt-6.2-sol"), legacy);
  checkLimit(limit("azure", "deployment"), Limit{428'000, 300'000, 128'000});
  checkLimit(limit("opencode", "grok-4.6"), full);
  checkLimit(limit("openai", "gpt-6.1-sol-fast"), current);
}
