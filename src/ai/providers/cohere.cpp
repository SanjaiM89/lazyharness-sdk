#include "ai/providers/cohere.hpp"

#include "ai/api.hpp"
#include "ai/protocols/cohere_chat.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/openai_embeddings.hpp"
#include "ai/route/auth.hpp"
#include "ai/schema/options.hpp"

namespace lazycode::ai::providers::cohere {

namespace {

constexpr const char *COMPATIBILITY_BASE_URL = "https://api.cohere.ai/compatibility/v1";

api::LanguageApi compatibilityApi() {
  api::LanguageSettings settings;
  settings.baseURL = COMPATIBILITY_BASE_URL;
  schema::LanguageModelCompatibility compatibility;
  compatibility.maxTokensField =
      lazycode::schema::model_compatibility::MaxTokensField::max_tokens;
  compatibility.reasoningField = "reasoning_content";
  settings.compatibility = api::ByModel<schema::LanguageModelCompatibility>(compatibility);
  schema::Capabilities capabilities;
  schema::Capabilities::Tools tools;
  tools.strict = false;
  capabilities.tools = tools;
  settings.capabilities = api::ByModel<schema::Capabilities>(capabilities);
  return api::withLanguage(protocols::openai_chat::api(), settings);
}

api::EmbeddingApi embeddingApi() {
  api::EmbeddingSettings settings;
  settings.baseURL = COMPATIBILITY_BASE_URL;
  return api::withEmbedding(protocols::openai_embeddings::api(), settings);
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "cohere";
  input.baseURL = std::string(protocols::cohere_chat::DEFAULT_BASE_URL);
  input.auth = route::auth::apiKey({"COHERE_API_KEY"});
  input.apis.byKind[api::Kind::language] = {protocols::cohere_chat::api(), compatibilityApi()};
  input.apis.byKind[api::Kind::embedding] = {embeddingApi()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> cohere(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(cohere(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

lazycode::Result<model::Model, schema::AIError> chatModel(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(chatModel(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings, std::string("chat-completions"));
}

lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(embeddingsModel(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings, std::string("openai-embeddings"));
}

}  // namespace lazycode::ai::providers::cohere
