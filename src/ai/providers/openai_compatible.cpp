#include "ai/providers/openai_compatible.hpp"

#include "ai/api.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/openai_embeddings.hpp"
#include "ai/route/auth.hpp"

namespace lazycode::ai::providers::openai_compatible {

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "openai-compatible";
  input.name = "OpenAI-compatible";
  input.idFromSettings = true;
  input.requireBaseURL = true;
  input.auth = route::auth::apiKey({});
  input.apis.byKind[api::Kind::language] = {protocols::openai_chat::api()};
  input.apis.byKind[api::Kind::embedding] = {protocols::openai_embeddings::api()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> openaiCompatible(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(openaiCompatible(settings))::err(factory.error());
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

}  // namespace lazycode::ai::providers::openai_compatible
