#include "ai/providers/xai.hpp"

#include <map>
#include <memory>
#include <string>

#include "ai/api.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::providers::xai {

namespace {

api::LanguageApi chatApi() {
  api::LanguageApi out = protocols::openai_chat::api();
  out.wire = std::make_shared<api::LanguageWire>(*out.wire);
  out.wire->headers = [](const route::Request &request) -> std::map<std::string, std::string> {
    if (!request.affinity) return {};
    return {{"x-grok-conv-id", *request.affinity}};
  };
  return out;
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "xai";
  input.baseURL = "https://api.x.ai/v1";
  input.auth = route::auth::apiKey({"XAI_API_KEY"});
  input.apis.byKind[api::Kind::language] = {chatApi()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> xai(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(xai(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

}  // namespace lazycode::ai::providers::xai
