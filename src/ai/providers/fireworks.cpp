#include "ai/providers/fireworks.hpp"

#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/openai_embeddings.hpp"
#include "ai/route/auth.hpp"

namespace lazycode::ai::providers::fireworks {

namespace {

api::LanguageApi languageApi() {
  api::LanguageApi out = protocols::openai_chat::api();
  api::LanguageSettings patch;
  schema::Capabilities capabilities;
  schema::Capabilities::Cache cache;
  cache.affinity = true;
  capabilities.cache = cache;
  patch.capabilities = capabilities;
  return api::withLanguage(std::move(out), patch);
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "fireworks";
  input.baseURL = "https://api.fireworks.ai/inference/v1";
  input.auth = route::auth::apiKey({"FIREWORKS_API_KEY"});
  input.apis.byKind[api::Kind::language] = {languageApi()};
  input.apis.byKind[api::Kind::embedding] = {protocols::openai_embeddings::api()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> fireworks(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(fireworks(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                 const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(embeddingsModel(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings, std::string("openai-embeddings"));
}

}  // namespace lazycode::ai::providers::fireworks
