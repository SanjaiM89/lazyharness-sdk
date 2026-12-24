#include "ai/providers/togetherai.hpp"

#include "ai/protocols/openai_chat.hpp"
#include "ai/route/auth.hpp"

namespace lazycode::ai::providers::togetherai {

namespace {

api::LanguageApi languageApi() {
  api::LanguageApi out = protocols::openai_chat::api();
  api::LanguageSettings patch;
  schema::LanguageModelCompatibility compatibility;
  compatibility.maxTokensField =
      lazycode::schema::model_compatibility::MaxTokensField::max_tokens;
  patch.compatibility = compatibility;
  schema::Capabilities capabilities;
  schema::Capabilities::Tools tools;
  tools.strict = false;
  capabilities.tools = tools;
  patch.capabilities = capabilities;
  return api::withLanguage(std::move(out), patch);
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "togetherai";
  input.baseURL = "https://api.together.xyz/v1";
  input.auth = route::auth::apiKey({"TOGETHER_API_KEY", "TOGETHER_AI_API_KEY"});
  input.apis.byKind[api::Kind::language] = {languageApi()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> togetherai(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(togetherai(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

}  // namespace lazycode::ai::providers::togetherai
