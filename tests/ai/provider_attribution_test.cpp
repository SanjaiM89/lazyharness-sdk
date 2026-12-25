#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <string>

#include "ai/provider_attribution.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::provider_plugin::attribution;
using lazycode::schema::Json;

namespace {

const std::string openaiCompatible = "@opencode/ai/providers/openai-compatible";

Provider &add(Catalog &catalog, const std::string &id) {
  Provider provider;
  provider.id = id;
  return catalog.providers[id] = provider;
}

}  // namespace

TEST_CASE("is registered so legacy referer headers can be applied", "[provider-attribution]") {
  const auto &ids = registeredPluginIds();
  REQUIRE(std::find(ids.begin(), ids.end(), "opencode.provider.kilo") != ids.end());
  REQUIRE(std::find(ids.begin(), ids.end(), "opencode.provider.llmgateway") != ids.end());
  REQUIRE(std::find(ids.begin(), ids.end(), "opencode.provider.nvidia") != ids.end());
  REQUIRE(std::find(ids.begin(), ids.end(), "opencode.provider.zenmux") != ids.end());
}

TEST_CASE("applies the legacy integration header", "[provider-attribution]") {
  Catalog catalog;
  auto &cerebras = add(catalog, "cerebras");
  cerebras.package = "@opencode/ai/providers/cerebras";
  cerebras.headers = std::map<std::string, std::string>{{"Existing", "1"}};
  applyCerebras(catalog);
  REQUIRE(catalog.providers.at("cerebras").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"Existing", "1"}, {"X-Cerebras-3rd-Party-Integration", "opencode"}}));
}

TEST_CASE("ignores non-Cerebras providers", "[provider-attribution]") {
  Catalog catalog;
  add(catalog, "groq");
  applyCerebras(catalog);
  REQUIRE_FALSE(catalog.providers.at("groq").headers.has_value());
}

TEST_CASE("applies the integration header to custom native Cerebras providers", "[provider-attribution]") {
  Catalog catalog;
  auto &custom = add(catalog, "custom-cerebras");
  custom.package = "@opencode/ai/providers/cerebras";
  custom.headers = std::map<std::string, std::string>{{"Existing", "1"}};
  applyCerebras(catalog);
  REQUIRE(catalog.providers.at("custom-cerebras").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"Existing", "1"}, {"X-Cerebras-3rd-Party-Integration", "opencode"}}));
}

TEST_CASE("applies legacy referer headers only to Kilo endpoints", "[provider-attribution]") {
  Catalog catalog;
  auto &kilo = add(catalog, "kilo");
  kilo.package = openaiCompatible;
  kilo.settings = Json{{"baseURL", "https://api.kilo.ai/api/gateway"}};
  kilo.headers = std::map<std::string, std::string>{{"Existing", "value"}};
  add(catalog, "openrouter");
  applyKilo(catalog);
  REQUIRE(catalog.providers.at("kilo").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"Existing", "value"}, {"HTTP-Referer", "https://opencode.ai/"}, {"X-Title", "opencode"}}));
  REQUIRE_FALSE(catalog.providers.at("openrouter").headers.has_value());
}

TEST_CASE("uses endpoint package matching instead of a provider ID guard", "[provider-attribution]") {
  Catalog catalog;
  auto &kilo = add(catalog, "kilo");
  kilo.package = "@opencode/ai/providers/kilo";
  auto &custom = add(catalog, "custom-kilo");
  custom.package = openaiCompatible;
  custom.settings = Json{{"baseURL", "https://api.kilo.ai/api/gateway"}};
  applyKilo(catalog);
  REQUIRE_FALSE(catalog.providers.at("kilo").headers.has_value());
  REQUIRE(catalog.providers.at("custom-kilo").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"HTTP-Referer", "https://opencode.ai/"}, {"X-Title", "opencode"}}));
}

TEST_CASE("applies legacy referer headers only to enabled llmgateway", "[provider-attribution]") {
  Catalog catalog;
  auto &gateway = add(catalog, "llmgateway");
  gateway.package = openaiCompatible;
  gateway.settings = Json{{"baseURL", "https://api.llmgateway.io/v1"}};
  gateway.headers = std::map<std::string, std::string>{{"Existing", "value"}};
  add(catalog, "openrouter");
  applyLLMGateway(catalog, {"llmgateway", "openrouter"});
  REQUIRE(catalog.providers.at("llmgateway").headers ==
          std::optional<std::map<std::string, std::string>>({{"Existing", "value"},
                                                             {"HTTP-Referer", "https://opencode.ai/"},
                                                             {"X-Title", "opencode"},
                                                             {"X-Source", "opencode"}}));
  REQUIRE_FALSE(catalog.providers.at("openrouter").headers.has_value());
}

TEST_CASE("does not apply legacy headers to a disabled llmgateway provider", "[provider-attribution]") {
  Catalog catalog;
  auto &gateway = add(catalog, "llmgateway");
  gateway.activation = "disabled";
  gateway.package = openaiCompatible;
  gateway.settings = Json{{"baseURL", "https://api.llmgateway.io/v1"}};
  applyLLMGateway(catalog, {"llmgateway"});
  REQUIRE(catalog.providers.at("llmgateway").activation == std::optional<std::string>("disabled"));
  REQUIRE_FALSE(catalog.providers.at("llmgateway").headers.has_value());
}

TEST_CASE("applies NVIDIA tracking headers only to nvidia", "[provider-attribution]") {
  Catalog catalog;
  auto &nvidia = add(catalog, "nvidia");
  nvidia.package = openaiCompatible;
  nvidia.settings = Json{{"baseURL", "https://integrate.api.nvidia.com/v1"}};
  nvidia.headers = std::map<std::string, std::string>{{"Existing", "value"}};
  add(catalog, "openrouter");
  applyNvidia(catalog);
  REQUIRE(catalog.providers.at("nvidia").headers ==
          std::optional<std::map<std::string, std::string>>({{"Existing", "value"},
                                                             {"HTTP-Referer", "https://opencode.ai/"},
                                                             {"X-Title", "opencode"},
                                                             {"X-BILLING-INVOKE-ORIGIN", "OpenCode"}}));
  REQUIRE_FALSE(catalog.providers.at("openrouter").headers.has_value());
}

TEST_CASE("adds billing origin for custom NVIDIA endpoints", "[provider-attribution]") {
  Catalog catalog;
  auto &nvidia = add(catalog, "nvidia");
  nvidia.package = openaiCompatible;
  nvidia.settings = Json{{"baseURL", "https://integrate.api.nvidia.com/v1"}};
  applyNvidia(catalog);
  REQUIRE(catalog.providers.at("nvidia").headers ==
          std::optional<std::map<std::string, std::string>>({{"HTTP-Referer", "https://opencode.ai/"},
                                                             {"X-Title", "opencode"},
                                                             {"X-BILLING-INVOKE-ORIGIN", "OpenCode"}}));
}

TEST_CASE("preserves an explicit NVIDIA billing origin header", "[provider-attribution]") {
  Catalog catalog;
  auto &nvidia = add(catalog, "nvidia");
  nvidia.package = openaiCompatible;
  nvidia.settings = Json{{"baseURL", "https://integrate.api.nvidia.com/v1"}};
  nvidia.headers = std::map<std::string, std::string>{{"X-BILLING-INVOKE-ORIGIN", "CustomOrigin"}};
  applyNvidia(catalog);
  REQUIRE(catalog.providers.at("nvidia").headers ==
          std::optional<std::map<std::string, std::string>>({{"HTTP-Referer", "https://opencode.ai/"},
                                                             {"X-Title", "opencode"},
                                                             {"X-BILLING-INVOKE-ORIGIN", "CustomOrigin"}}));
}

TEST_CASE("applies the exact legacy Zenmux headers", "[provider-attribution]") {
  Catalog catalog;
  auto &zenmux = add(catalog, "zenmux");
  zenmux.package = openaiCompatible;
  zenmux.settings = Json{{"baseURL", "https://zenmux.ai/api/v1"}};
  applyZenmux(catalog);
  const auto headers = catalog.providers.at("zenmux").headers;
  REQUIRE(headers == std::optional<std::map<std::string, std::string>>(
                         {{"HTTP-Referer", "https://opencode.ai/"}, {"X-Title", "opencode"}}));
  REQUIRE(headers->size() == 2);
}

TEST_CASE("merges legacy Zenmux headers with existing headers", "[provider-attribution]") {
  Catalog catalog;
  auto &zenmux = add(catalog, "zenmux");
  zenmux.package = openaiCompatible;
  zenmux.settings = Json{{"baseURL", "https://zenmux.ai/api/v1"}};
  zenmux.headers = std::map<std::string, std::string>{{"Existing", "value"}};
  applyZenmux(catalog);
  REQUIRE(catalog.providers.at("zenmux").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"Existing", "value"}, {"HTTP-Referer", "https://opencode.ai/"}, {"X-Title", "opencode"}}));
}

TEST_CASE("lets configured Zenmux legacy headers override defaults", "[provider-attribution]") {
  Catalog catalog;
  auto &zenmux = add(catalog, "zenmux");
  zenmux.package = openaiCompatible;
  zenmux.settings = Json{{"baseURL", "https://zenmux.ai/api/v1"}};
  zenmux.headers = std::map<std::string, std::string>{
      {"HTTP-Referer", "https://example.com/"}, {"X-Title", "custom-title"}};
  applyZenmux(catalog);
  REQUIRE(catalog.providers.at("zenmux").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"HTTP-Referer", "https://example.com/"}, {"X-Title", "custom-title"}}));
}

TEST_CASE("guards legacy Zenmux headers to the exact zenmux provider id", "[provider-attribution]") {
  Catalog catalog;
  auto &openrouter = add(catalog, "openrouter");
  openrouter.headers = std::map<std::string, std::string>{
      {"HTTP-Referer", "https://example.com/"}, {"X-Title", "custom-title"}};
  applyZenmux(catalog);
  REQUIRE(catalog.providers.at("openrouter").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"HTTP-Referer", "https://example.com/"}, {"X-Title", "custom-title"}}));
}

TEST_CASE("attribution matching requires package and exact endpoint settings", "[provider-attribution]") {
  Catalog catalog;
  auto &wrongPackage = add(catalog, "wrong-package");
  wrongPackage.package = openaiCompatible + "/other";
  wrongPackage.settings = Json{{"baseURL", "https://api.kilo.ai/api/gateway"}};
  auto &wrongURL = add(catalog, "wrong-url");
  wrongURL.package = openaiCompatible;
  wrongURL.settings = Json{{"baseURL", "https://api.kilo.ai/api/gateway/"}};
  auto &missingURL = add(catalog, "missing-url");
  missingURL.package = openaiCompatible;
  auto &nonString = add(catalog, "non-string");
  nonString.package = openaiCompatible;
  nonString.settings = Json{{"baseURL", 42}};
  applyKilo(catalog);
  for (const char *id : {"wrong-package", "wrong-url", "missing-url", "non-string"}) {
    REQUIRE_FALSE(catalog.providers.at(id).headers.has_value());
  }

  Catalog noPackage;
  auto &anonymous = add(noPackage, "kilo");
  anonymous.settings = Json{{"baseURL", "https://api.kilo.ai/api/gateway"}};
  applyKilo(noPackage);
  REQUIRE_FALSE(noPackage.providers.at("kilo").headers.has_value());
}

TEST_CASE("attribution stamping respects configured-only gating and overwrite rules", "[provider-attribution]") {
  Catalog catalog;
  auto &gateway = add(catalog, "llmgateway");
  gateway.package = openaiCompatible;
  gateway.settings = Json{{"baseURL", "https://api.llmgateway.io/v1"}};
  applyLLMGateway(catalog, {});
  REQUIRE_FALSE(catalog.providers.at("llmgateway").headers.has_value());

  Catalog overwrite;
  auto &kilo = add(overwrite, "kilo");
  kilo.package = openaiCompatible;
  kilo.settings = Json{{"baseURL", "https://api.kilo.ai/api/gateway"}};
  kilo.headers = std::map<std::string, std::string>{
      {"HTTP-Referer", "https://custom.example/"}, {"X-Other", "kept"}};
  applyKilo(overwrite);
  REQUIRE(overwrite.providers.at("kilo").headers ==
          std::optional<std::map<std::string, std::string>>(
              {{"HTTP-Referer", "https://opencode.ai/"}, {"X-Other", "kept"}, {"X-Title", "opencode"}}));

  Catalog disabledCerebras;
  auto &cerebras = add(disabledCerebras, "cerebras");
  cerebras.package = "@opencode/ai/providers/cerebras";
  cerebras.activation = "disabled";
  applyCerebras(disabledCerebras);
  REQUIRE(cerebras.headers.has_value());
}

TEST_CASE("stamp fills missing headers and preserves listed user wins", "[provider-attribution]") {
  const Rule rule = nvidiaRule();
  const auto empty = stamp(rule, std::nullopt);
  REQUIRE(empty == std::map<std::string, std::string>{{"HTTP-Referer", "https://opencode.ai/"},
                                                       {"X-Title", "opencode"},
                                                       {"X-BILLING-INVOKE-ORIGIN", "OpenCode"}});

  const auto configured = stamp(
      rule, std::map<std::string, std::string>{{"HTTP-Referer", "https://custom.example/"},
                                               {"X-BILLING-INVOKE-ORIGIN", "Custom"}});
  REQUIRE(configured == std::map<std::string, std::string>{{"HTTP-Referer", "https://opencode.ai/"},
                                                           {"X-Title", "opencode"},
                                                           {"X-BILLING-INVOKE-ORIGIN", "Custom"}});
}
