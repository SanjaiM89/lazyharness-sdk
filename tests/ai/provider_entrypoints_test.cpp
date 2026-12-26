#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/provider.hpp"
#include "ai/providers/azure.hpp"
#include "ai/providers/openai.hpp"
#include "ai/providers/openai_compatible.hpp"
#include "ai/schema/errors.hpp"
#include "schema/codec.hpp"

namespace {

namespace api = lazycode::ai::api;
namespace ais = lazycode::ai::schema;
namespace azure = lazycode::ai::providers::azure;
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

TEST_CASE("Azure entrypoints select Chat Completions, embeddings and Messages", "[provider-entrypoints]") {
  provider::Settings settings = fixtureSettings();
  settings.extra = Json{{"resourceName", "fixture"}};

  const auto chat = azure::chatModel("gpt-4o", settings);
  REQUIRE(chat);
  REQUIRE(chat.value().provider == "azure");
  REQUIRE(chat.value().kind == api::Kind::language);
  REQUIRE(chat.value().language.has_value());
  REQUIRE(chat.value().language->api.name == "chat-completions");
  REQUIRE(api::baseURL(chat.value().language->api.host.baseURL, "gpt-4o") ==
          std::optional<std::string>("https://fixture.openai.azure.com/openai/v1"));

  const auto embedding = azure::embeddingsModel("text-embedding-3-small", settings);
  REQUIRE(embedding);
  REQUIRE(embedding.value().provider == "azure");
  REQUIRE(embedding.value().kind == api::Kind::embedding);
  REQUIRE(embedding.value().deployment.has_value());
  REQUIRE(std::get<api::EmbeddingApi>(embedding.value().deployment->api).name == "openai-embeddings");
  REQUIRE(api::baseURL(std::get<api::EmbeddingApi>(embedding.value().deployment->api).host.baseURL,
                       "text-embedding-3-small") ==
          std::optional<std::string>("https://fixture.openai.azure.com/openai/v1"));

  const auto messages = azure::messagesModel("claude-haiku-4-5", settings);
  REQUIRE(messages);
  REQUIRE(messages.value().provider == "azure");
  REQUIRE(messages.value().kind == api::Kind::language);
  REQUIRE(messages.value().language.has_value());
  REQUIRE(messages.value().language->api.name == "messages");
  REQUIRE(api::baseURL(messages.value().language->api.host.baseURL, "claude-haiku-4-5") ==
          std::optional<std::string>("https://fixture.services.ai.azure.com/anthropic/v1"));

  const auto missing = azure::chatModel("gpt-4o", fixtureSettings());
  REQUIRE_FALSE(missing);
  REQUIRE(ais::tag(missing.error().reason) == "ProviderConfiguration");
  const auto &reason = std::get<ais::ProviderConfiguration>(missing.error().reason);
  REQUIRE(reason.message == "Azure requires resourceName or baseURL");
}
