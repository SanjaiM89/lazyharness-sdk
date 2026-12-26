#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/connection.hpp"
#include "schema/provider.hpp"
#include "schema/provider_openrouter.hpp"
#include "util/app.hpp"
#include "util/shared_cache.hpp"

using namespace lazycode::schema;
using namespace lazycode::schema::provider_openrouter;

namespace {

provider::Settings settingsFrom(const Json &value) {
  const auto decoded = decode<provider::Settings>(value);
  REQUIRE(decoded.hasValue());
  return decoded.value();
}

}  // namespace

TEST_CASE("OpenRouter provider helper resolves base URLs and cache keys", "[provider-openrouter]") {
  REQUIRE(resolveBaseURL(std::nullopt) == std::string("https://openrouter.ai/api/v1"));
  REQUIRE(resolveBaseURL(std::string("")) == std::string("https://openrouter.ai/api/v1"));
  REQUIRE(resolveBaseURL(std::string("   ")) == std::string("https://openrouter.ai/api/v1"));
  REQUIRE(resolveBaseURL(std::string(" https://eu.openrouter.ai/api/v1/// ")) ==
          std::string("https://eu.openrouter.ai/api/v1"));
  REQUIRE(resolveBaseURL(std::string("http://localhost:8080/v1")) == std::string("http://localhost:8080/v1"));
  REQUIRE_FALSE(resolveBaseURL(std::string("ftp://openrouter.ai/api/v1")).has_value());
  REQUIRE_FALSE(resolveBaseURL(std::string("not a url")).has_value());
  REQUIRE_FALSE(resolveBaseURL(std::string("///")).has_value());

  const std::string fingerprint = lazycode::util::shared_cache::fingerprint("sk-or-test");
  REQUIRE(configKey(std::nullopt) == "https://openrouter.ai/api/v1:");
  REQUIRE(configKey(settingsFrom(Json::object())) == "https://openrouter.ai/api/v1:");
  REQUIRE(configKey(settingsFrom(Json{{"apiKey", ""}})) == "https://openrouter.ai/api/v1:");
  REQUIRE(configKey(settingsFrom(Json{{"apiKey", "sk-or-test"}})) ==
          "https://openrouter.ai/api/v1:" + fingerprint);
  REQUIRE(configKey(settingsFrom(
              Json{{"baseURL", "https://eu.openrouter.ai/api/v1/"}, {"apiKey", "sk-or-test"}})) ==
          "https://eu.openrouter.ai/api/v1:" + fingerprint);
  REQUIRE(configKey(settingsFrom(Json{{"baseURL", "ftp://invalid"}, {"apiKey", "sk-or-test"}})) ==
          ":" + fingerprint);

  connection::CredentialInfo credential;
  credential.id = "cred-1";
  credential.label = "OpenRouter key";
  credential.method = connection::Method::key;
  REQUIRE(modelsKey(connection::Info{credential}, "sk-or-test", "https://openrouter.ai/api/v1") ==
          "openrouter:" + connection::key(connection::Info{credential}).value() + ":" + fingerprint +
              ":https://openrouter.ai/api/v1");
  REQUIRE(connection::key(connection::Info{credential}) == std::optional<std::string>("credential:cred-1"));
  REQUIRE(modelsKey(std::nullopt, "sk-or-test", "https://openrouter.ai/api/v1") ==
          "openrouter:settings:" + fingerprint + ":https://openrouter.ai/api/v1");
}

TEST_CASE("OpenRouter provider helper builds the user-models request and decodes ids tolerantly", "[provider-openrouter]") {
  const lazycode::util::app::Info appInfo{"opencode", "1.2.3", "prod"};
  const auto request = userModelsRequest("https://eu.openrouter.ai/api/v1", "sk-or-test", appInfo);
  REQUIRE(request.method == "GET");
  REQUIRE(request.url == "https://eu.openrouter.ai/api/v1/models/user?output_modalities=all");
  REQUIRE(request.headers ==
          std::map<std::string, std::string>{{"Accept", "application/json"},
                                             {"Authorization", "Bearer sk-or-test"},
                                             {"HTTP-Referer", "https://opencode.ai/"},
                                             {"User-Agent", lazycode::util::app::useragent(appInfo)},
                                             {"X-Title", "opencode"}});

  const auto decoded = decodeUserModels(Json{{"data",
                                              Json::array({Json{{"id", "anthropic/claude-sonnet-4-6"}},
                                                           Json{{"id", 42}},
                                                           Json{{"id", ""}},
                                                           Json{{"other", "missing"}},
                                                           "not an object",
                                                           Json{{"id", "google/imagen-4"}},
                                                           Json{{"id", "anthropic/claude-sonnet-4-6"}}})}});
  REQUIRE(decoded);
  REQUIRE(decoded.value() ==
          std::vector<std::string>{"anthropic/claude-sonnet-4-6", "google/imagen-4"});

  const auto empty = decodeUserModels(Json{{"data", Json::array()}});
  REQUIRE(empty);
  REQUIRE(empty.value().empty());

  REQUIRE_FALSE(decodeUserModels(Json::array()).hasValue());
  REQUIRE_FALSE(decodeUserModels(Json::object()).hasValue());
  REQUIRE_FALSE(decodeUserModels(Json{{"data", "nope"}}).hasValue());
}

TEST_CASE("OpenRouter provider helper applies referer headers and filters discovered models", "[provider-openrouter]") {
  Catalog catalog;
  catalog.providers.push_back(Provider{"openrouter",
                                       std::string("@opencode/ai/providers/openrouter"),
                                       std::map<std::string, std::string>{{"Existing", "value"}}});
  catalog.providers.push_back(Provider{"nvidia", std::nullopt, std::nullopt});
  catalog.providers.push_back(Provider{"other", std::string("other-package"), std::nullopt});
  catalog.models = {
      ModelRef{"openrouter", "anthropic/claude-sonnet-4-6", std::nullopt},
      ModelRef{"openrouter", "google/imagen-4", std::nullopt},
      ModelRef{"openrouter", "alias-id", std::optional<std::string>("google/imagen-4")},
      ModelRef{"openrouter", "openai/gpt-5", std::optional<std::string>("openai/gpt-5-kept")},
      ModelRef{"openai", "gpt-5", std::nullopt},
  };

  applyProviderHeaders(catalog);
  REQUIRE(catalog.providers[0].headers ==
          std::optional<std::map<std::string, std::string>>(
              std::map<std::string, std::string>{{"Existing", "value"},
                                                 {"HTTP-Referer", "https://opencode.ai/"},
                                                 {"X-Title", "opencode"}}));
  REQUIRE_FALSE(catalog.providers[1].headers.has_value());
  REQUIRE_FALSE(catalog.providers[2].headers.has_value());

  filterModels(catalog, std::nullopt);
  REQUIRE(catalog.models.size() == 5);

  filterModels(catalog, AllowedModels{"anthropic/claude-sonnet-4-6", "google/imagen-4", "openai/gpt-5-kept"});
  REQUIRE(catalog.models ==
          std::vector<ModelRef>{
              ModelRef{"openrouter", "anthropic/claude-sonnet-4-6", std::nullopt},
              ModelRef{"openrouter", "google/imagen-4", std::nullopt},
              ModelRef{"openrouter", "alias-id", std::optional<std::string>("google/imagen-4")},
              ModelRef{"openrouter", "openai/gpt-5", std::optional<std::string>("openai/gpt-5-kept")},
              ModelRef{"openai", "gpt-5", std::nullopt},
          });
}
