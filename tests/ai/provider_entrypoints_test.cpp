#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/openai.hpp"
#include "ai/providers/openai_compatible.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace ais = lazycode::ai::schema;
namespace openai = lazycode::ai::providers::openai;
namespace openai_compatible = lazycode::ai::providers::openai_compatible;
namespace provider = lazycode::ai::provider;

using Json = lazycode::schema::Json;

provider::Settings fixtureSettings() {
  provider::Settings settings;
  settings.apiKey = provider::ApiKeySetting{std::string("fixture")};
  return settings;
}

}  // namespace

TEST_CASE("OpenAI chat entrypoint selects Chat Completions", "[provider-entrypoints]") {
  const auto model = openai::chatModel("gpt-5", fixtureSettings());
  REQUIRE(model);
  REQUIRE(model.value().provider == "openai");
  REQUIRE(model.value().kind == api::Kind::language);
  REQUIRE(model.value().language.has_value());
  REQUIRE(model.value().language->api.name == "chat-completions");
  REQUIRE(api::baseURL(model.value().language->api.host.baseURL, "gpt-5") ==
          std::optional<std::string>("https://api.openai.com/v1"));
  const auto fromEnv = openai::chatModel("gpt-5", provider::Settings{});
  REQUIRE(fromEnv);
  REQUIRE(fromEnv.value().auth.vars == std::vector<std::string>{"OPENAI_API_KEY"});

  provider::Settings settings = fixtureSettings();
  settings.extra = Json{{"organization", "org-fixture"}, {"project", "proj-fixture"}};
  const auto scoped = openai::chatModel("gpt-5", settings);
  REQUIRE(scoped);
  REQUIRE(scoped.value().language->options.has_value());
  REQUIRE(scoped.value().language->options->http.has_value());
  REQUIRE(scoped.value().language->options->http->headers ==
          std::optional<std::map<std::string, std::string>>(
              std::map<std::string, std::string>{{"OpenAI-Organization", "org-fixture"},
                                                 {"OpenAI-Project", "proj-fixture"}}));
}

TEST_CASE("OpenAI embeddings entrypoint selects OpenAI Embeddings", "[provider-entrypoints]") {
  const auto model = openai::embeddingsModel("text-embedding-3-small", fixtureSettings());
  REQUIRE(model);
  REQUIRE(model.value().provider == "openai");
  REQUIRE(model.value().kind == api::Kind::embedding);
  REQUIRE(model.value().deployment.has_value());
  const auto &embedding = std::get<api::EmbeddingApi>(model.value().deployment->api);
  REQUIRE(embedding.name == "openai-embeddings");
  REQUIRE(api::baseURL(embedding.host.baseURL, "text-embedding-3-small") ==
          std::optional<std::string>("https://api.openai.com/v1"));
  const auto fromEnv = openai::embeddingsModel("text-embedding-3-small", provider::Settings{});
  REQUIRE(fromEnv);
  REQUIRE(fromEnv.value().auth.vars == std::vector<std::string>{"OPENAI_API_KEY"});
}

TEST_CASE("OpenAI-compatible embeddings entrypoint selects OpenAI Embeddings", "[provider-entrypoints]") {
  provider::Settings settings = fixtureSettings();
  settings.baseURL = "https://gateway.example/v1";
  const auto model = openai_compatible::embeddingsModel("embed-model", settings);
  REQUIRE(model);
  REQUIRE(model.value().provider == "openai-compatible");
  REQUIRE(model.value().kind == api::Kind::embedding);
  REQUIRE(model.value().deployment.has_value());
  const auto &embedding = std::get<api::EmbeddingApi>(model.value().deployment->api);
  REQUIRE(embedding.name == "openai-embeddings");
  REQUIRE(api::baseURL(embedding.host.baseURL, "embed-model") ==
          std::optional<std::string>("https://gateway.example/v1"));

  const auto missingBase = openai_compatible::embeddingsModel("embed-model", fixtureSettings());
  REQUIRE_FALSE(missingBase);
  REQUIRE(ais::tag(missingBase.error().reason) == "ProviderConfiguration");
  const auto &reason = std::get<ais::ProviderConfiguration>(missingBase.error().reason);
  REQUIRE(reason.message == "OpenAI-compatible providers require a baseURL");
}
