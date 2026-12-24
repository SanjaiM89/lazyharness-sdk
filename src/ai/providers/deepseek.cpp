#include "ai/providers/deepseek.hpp"

#include "ai/protocols/openai_chat.hpp"
#include "ai/route/auth.hpp"

namespace lazycode::ai::providers::deepseek {

namespace {

api::LanguageApi languageApi() {
  api::LanguageApi out = protocols::openai_chat::api();
  api::LanguageSettings patch;
  schema::LanguageModelCompatibility compatibility;
  compatibility.maxTokensField =
      lazycode::schema::model_compatibility::MaxTokensField::max_tokens;
  patch.compatibility = compatibility;
  return api::withLanguage(std::move(out), patch);
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "deepseek";
  input.baseURL = "https://api.deepseek.com/v1";
  input.auth = route::auth::apiKey({"DEEPSEEK_API_KEY"});
  input.apis.byKind[api::Kind::language] = {languageApi()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> deepseek(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(deepseek(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

}  // namespace lazycode::ai::providers::deepseek
