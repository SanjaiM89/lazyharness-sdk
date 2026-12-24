#include "ai/providers/anthropic_compatible.hpp"

#include "ai/protocols/anthropic_messages.hpp"
#include "ai/route/auth.hpp"

namespace lazycode::ai::providers::anthropic_compatible {

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "anthropic-compatible";
  input.idFromSettings = true;
  input.name = "Anthropic-compatible";
  input.requireBaseURL = true;
  input.auth = route::auth::apiKey({}, "x-api-key", std::nullopt, true);
  input.apis.byKind[api::Kind::language] = {protocols::anthropic_messages::api()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> anthropicCompatible(const Settings &settings) {
  const auto factory = declaration();
  if (!factory) return decltype(anthropicCompatible(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  const auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

}  // namespace lazycode::ai::providers::anthropic_compatible
