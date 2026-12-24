#include "ai/providers/anthropic.hpp"

#include "ai/protocols/anthropic_messages.hpp"
#include "ai/providers/catalog/anthropic.hpp"
#include "ai/route/auth.hpp"

namespace lazycode::ai::providers::anthropic {

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "anthropic";
  input.name = "Anthropic";
  input.baseURL = api::BaseURL(std::string(protocols::anthropic_messages::DEFAULT_BASE_URL));
  input.auth = route::auth::apiKey({"ANTHROPIC_API_KEY"}, "x-api-key", std::nullopt, true);
  input.catalog = catalog::anthropic();
  input.apis.byKind[api::Kind::language] = {protocols::anthropic_messages::api()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> anthropic(const Settings &settings) {
  const auto factory = declaration();
  if (!factory) return lazycode::Result<provider::Provider, schema::AIError>::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  const auto factory = declaration();
  if (!factory) return lazycode::Result<model::Model, schema::AIError>::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

}  // namespace lazycode::ai::providers::anthropic
