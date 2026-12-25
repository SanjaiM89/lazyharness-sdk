#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/provider_databricks.hpp"
#include "schema/codec.hpp"

using namespace lazycode::ai::provider_plugin::databricks;
using lazycode::schema::Json;

namespace {

Catalog baseCatalog(const std::string &baseURL) {
  Catalog catalog;
  Provider provider;
  provider.id = "databricks";
  provider.settings = Json{{"baseURL", baseURL}, {"native", Json{{"keep", true}}}};
  catalog.providers["databricks"] = provider;
  return catalog;
}

EnvLookup hostEnv(const std::string &host) {
  return [host](const std::string &name) -> std::optional<std::string> {
    if (name == "DATABRICKS_HOST") return host;
    return std::nullopt;
  };
}

}  // namespace

TEST_CASE("fills the base URL from a bare host", "[provider-databricks]") {
  auto catalog = baseCatalog("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1");
  applyPlugin(catalog, hostEnv("adb-123.azuredatabricks.net"));
  REQUIRE(catalog.providers.at("databricks").settings.at("baseURL") ==
          Json("https://adb-123.azuredatabricks.net/ai-gateway/mlflow/v1"));
}

TEST_CASE("fills the base URL from a host that includes the scheme", "[provider-databricks]") {
  auto catalog = baseCatalog("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1");
  applyPlugin(catalog, hostEnv("https://adb-123.azuredatabricks.net/"));
  REQUIRE(catalog.providers.at("databricks").settings.at("baseURL") ==
          Json("https://adb-123.azuredatabricks.net/ai-gateway/mlflow/v1"));
}

TEST_CASE("databricks host normalization strips one scheme and trailing slashes", "[provider-databricks]") {
  REQUIRE(normalizeHost(std::optional<std::string>("adb-123.azuredatabricks.net")) ==
          std::optional<std::string>("adb-123.azuredatabricks.net"));
  REQUIRE(normalizeHost(std::optional<std::string>("https://adb-123.azuredatabricks.net/")) ==
          std::optional<std::string>("adb-123.azuredatabricks.net"));
  REQUIRE(normalizeHost(std::optional<std::string>("HTTPS://Host///")) == std::optional<std::string>("Host"));
  REQUIRE(normalizeHost(std::optional<std::string>("http://host/")) == std::optional<std::string>("host"));
  REQUIRE_FALSE(normalizeHost(std::optional<std::string>("https://///")).has_value());
  REQUIRE_FALSE(normalizeHost(std::optional<std::string>("")).has_value());
  REQUIRE_FALSE(normalizeHost(std::nullopt).has_value());
}

TEST_CASE("databricks provider transform preserves settings and skips inapplicable hosts",
          "[provider-databricks]") {
  auto catalog = baseCatalog("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1");
  applyPlugin(catalog, hostEnv("host-a"));
  REQUIRE((catalog.providers.at("databricks").settings ==
           Json{{"baseURL", "https://host-a/ai-gateway/mlflow/v1"}, {"native", Json{{"keep", true}}}}));

  auto noPlaceholder = baseCatalog("https://fixed.example/v1");
  applyPlugin(noPlaceholder, hostEnv("host-a"));
  REQUIRE(noPlaceholder.providers.at("databricks").settings.at("baseURL") == Json("https://fixed.example/v1"));

  auto noEnv = baseCatalog("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1");
  applyPlugin(noEnv, [](const std::string &) -> std::optional<std::string> { return std::nullopt; });
  REQUIRE(noEnv.providers.at("databricks").settings.at("baseURL") ==
          Json("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1"));

  auto emptyHost = baseCatalog("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1");
  applyPlugin(emptyHost, hostEnv("///"));
  REQUIRE(emptyHost.providers.at("databricks").settings.at("baseURL") ==
          Json("https://${DATABRICKS_HOST}/ai-gateway/mlflow/v1"));

  Catalog missingProvider;
  applyProvider(missingProvider, hostEnv("host-a"));
  REQUIRE(missingProvider.providers.empty());

  Catalog nonStringSettings;
  Provider other;
  other.id = "databricks";
  other.settings = Json{{"baseURL", 42}};
  nonStringSettings.providers["databricks"] = other;
  applyProvider(nonStringSettings, hostEnv("host-a"));
  REQUIRE(nonStringSettings.providers.at("databricks").settings.at("baseURL") == Json(42));
}

TEST_CASE("databricks integration transform sets the token env method", "[provider-databricks]") {
  Catalog catalog;
  applyIntegration(catalog);
  REQUIRE((catalog.integrations.at("databricks").methods ==
           std::vector<Json>{Json{{"type", "env"}, {"names", Json::array({"DATABRICKS_TOKEN"})}}}));

  Integration existing;
  existing.id = "databricks";
  existing.methods = {Json{{"type", "oauth"}, {"id", "login"}},
                      Json{{"type", "env"}, {"names", Json::array({"OLD_TOKEN"})}},
                      Json{{"type", "key"}, {"label", "Key"}}};
  catalog.integrations["databricks"] = existing;
  applyIntegration(catalog);
  REQUIRE((catalog.integrations.at("databricks").methods ==
           std::vector<Json>{Json{{"type", "oauth"}, {"id", "login"}},
                             Json{{"type", "env"}, {"names", Json::array({"DATABRICKS_TOKEN"})}},
                             Json{{"type", "key"}, {"label", "Key"}}}));
}

TEST_CASE("databricks model transform applies anthropic cache format only to Databricks Claude models",
          "[provider-databricks]") {
  Catalog catalog;
  catalog.models = {
      Model{"databricks", "claude-sonnet", std::nullopt, Json::object()},
      Model{"databricks", "alias", "claude-custom", Json::object()},
      Model{"databricks", "custom", "meta/llama", Json::object()},
      Model{"other", "claude-sonnet", std::nullopt, Json::object()},
      Model{"databricks", "claude-existing", std::nullopt,
            Json{{"cacheFormat", "alibaba"}, {"reasoningField", "reasoning_content"}}},
  };
  applyModels(catalog);
  REQUIRE((catalog.models[0].compatibility == Json{{"cacheFormat", "anthropic"}}));
  REQUIRE((catalog.models[1].compatibility == Json{{"cacheFormat", "anthropic"}}));
  REQUIRE(catalog.models[2].compatibility == Json::object());
  REQUIRE(catalog.models[3].compatibility == Json::object());
  REQUIRE((catalog.models[4].compatibility ==
           Json{{"cacheFormat", "alibaba"}, {"reasoningField", "reasoning_content"}}));
}
