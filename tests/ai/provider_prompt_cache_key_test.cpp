#include <catch2/catch_test_macros.hpp>

#include <map>
#include <string>
#include <vector>

#include "ai/provider_prompt_cache_key.hpp"
#include "schema/model_compatibility.hpp"
#include "schema/provider.hpp"

using namespace lazycode::ai::provider_plugin::prompt_cache_key;
using lazycode::schema::model_compatibility::CacheFormat;
using lazycode::schema::provider::Info;
using Catalog = std::map<std::string, Info>;

TEST_CASE("lists the audited unscoped prompt cache key providers") {
  const std::vector<std::string> expected = {
      "abliteration-ai", "aihubmix",         "anyapi",   "auriko",  "edenai", "jalapeno",
      "llama",           "morph",            "snowflake-cortex", "tencent-tokenhub", "upstage", "venice",
  };
  CHECK(providerIDs() == expected);
}

TEST_CASE("sets prompt cache key support on present providers only") {
  Catalog catalog;
  for (const auto &id : providerIDs()) catalog.emplace(id, lazycode::schema::provider::empty(id));
  auto other = lazycode::schema::provider::empty("other");
  other.compatibility = lazycode::schema::model_compatibility::ProviderCompatibility{};
  other.compatibility->supportsPromptCacheKey = false;
  catalog["other"] = other;

  applyPlugin(catalog);

  REQUIRE(catalog.size() == providerIDs().size() + 1);
  for (const auto &id : providerIDs()) {
    const auto &provider = catalog.at(id);
    REQUIRE(provider.compatibility.has_value());
    CHECK(provider.compatibility->supportsPromptCacheKey == std::optional<bool>(true));
  }
  REQUIRE(catalog.at("other").compatibility.has_value());
  CHECK(catalog.at("other").compatibility->supportsPromptCacheKey == std::optional<bool>(false));
}

TEST_CASE("preserves provider compatibility fields while enabling prompt cache keys") {
  Catalog catalog;
  auto provider = lazycode::schema::provider::empty("aihubmix");
  lazycode::schema::model_compatibility::ProviderCompatibility compatibility;
  compatibility.cacheFormat = CacheFormat::anthropic;
  compatibility.requireSignature = false;
  compatibility.supportsPromptCacheKey = false;
  provider.compatibility = compatibility;
  catalog["aihubmix"] = provider;

  applyPlugin(catalog);

  const auto &updated = catalog.at("aihubmix");
  REQUIRE(updated.compatibility.has_value());
  CHECK(updated.compatibility->supportsPromptCacheKey == std::optional<bool>(true));
  CHECK(updated.compatibility->cacheFormat == std::optional<CacheFormat>(CacheFormat::anthropic));
  CHECK(updated.compatibility->requireSignature == std::optional<bool>(false));
}

TEST_CASE("creates provider compatibility when the provider has none") {
  Catalog catalog;
  catalog["venice"] = lazycode::schema::provider::empty("venice");
  REQUIRE_FALSE(catalog.at("venice").compatibility.has_value());

  applyPlugin(catalog);

  REQUIRE(catalog.at("venice").compatibility.has_value());
  CHECK(catalog.at("venice").compatibility->supportsPromptCacheKey == std::optional<bool>(true));
  CHECK_FALSE(catalog.at("venice").compatibility->requireSignature.has_value());
}

TEST_CASE("leaves unlisted providers untouched") {
  Catalog catalog;
  auto provider = lazycode::schema::provider::empty("openai");
  provider.compatibility = lazycode::schema::model_compatibility::ProviderCompatibility{};
  provider.compatibility->supportsPromptCacheKey = false;
  catalog["openai"] = provider;

  applyPlugin(catalog);

  REQUIRE(catalog.at("openai").compatibility.has_value());
  CHECK(catalog.at("openai").compatibility->supportsPromptCacheKey == std::optional<bool>(false));
  CHECK(catalog.size() == 1);
}
