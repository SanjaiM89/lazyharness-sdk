#include "ai/providers/groq.hpp"

#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/shared.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/wire.hpp"

namespace lazycode::ai::providers::groq {

namespace {

using Json = lazycode::schema::Json;

route::LanguageProtocol protocol() {
  route::protocol::ExtendPatch<Json, std::string, Json, Json, route::Request> patch;
  patch.id = "groq-chat";
  patch.nativeKeys = {"includeReasoning", "user", "serviceTier"};
  patch.from = [](const route::Request &request,
                  const std::function<asio::awaitable<lazycode::Result<Json, schema::AIError>>(
                      const route::Request &)> &base)
      -> asio::awaitable<lazycode::Result<Json, schema::AIError>> {
    using Outcome = lazycode::Result<Json, schema::AIError>;
    const Json native = request.native && request.native->is_object() ? *request.native : Json::object();
    std::optional<bool> includeReasoning;
    std::optional<std::string> user;
    if (const auto it = native.find("includeReasoning"); it != native.end() && !it->is_null()) {
      if (!it->is_boolean()) co_return Outcome::err(protocols::shared::invalidRequest("includeReasoning must be a boolean"));
      includeReasoning = it->get<bool>();
    }
    if (const auto it = native.find("user"); it != native.end() && !it->is_null()) {
      if (!it->is_string()) co_return Outcome::err(protocols::shared::invalidRequest("user must be a string"));
      user = it->get<std::string>();
    }
    auto built = co_await base(request);
    if (!built) co_return built;
    Json body = std::move(built).value();
    const bool gptOSS = request.model.id.rfind("openai/gpt-oss-", 0) == 0;
    if (!gptOSS) {
      body["reasoning_format"] = "parsed";
    } else if (includeReasoning) {
      body["include_reasoning"] = *includeReasoning;
    }
    if (user) body["user"] = *user;
    co_return Outcome::ok(std::move(body));
  };
  return route::protocol::extend(protocols::openai_chat::protocol(), patch);
}

api::LanguageApi languageApi() {
  api::LanguageApi out = protocols::openai_chat::api();
  out.wire = std::make_shared<api::LanguageWire>(*out.wire);
  out.wire->protocol = protocol();
  api::LanguageSettings settings;
  schema::LanguageModelCompatibility compatibility;
  compatibility.maxTokensField =
      lazycode::schema::model_compatibility::MaxTokensField::max_completion_tokens;
  compatibility.reasoningField = "reasoning";
  compatibility.requireReasoning = false;
  settings.compatibility = compatibility;
  schema::Capabilities capabilities;
  schema::Capabilities::Tools tools;
  tools.strict = false;
  capabilities.tools = tools;
  settings.capabilities = capabilities;
  return api::withLanguage(std::move(out), settings);
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  provider::Input input;
  input.id = "groq";
  input.baseURL = "https://api.groq.com/openai/v1";
  input.auth = route::auth::apiKey({"GROQ_API_KEY"});
  input.apis.byKind[api::Kind::language] = {languageApi()};
  return provider::make(std::move(input));
}

lazycode::Result<provider::Provider, schema::AIError> groq(const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(groq(settings))::err(factory.error());
  return factory.value()(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto factory = declaration();
  if (!factory) return decltype(model(modelID, settings))::err(factory.error());
  return provider::entrypoint(factory.value(), modelID, settings);
}

}  // namespace lazycode::ai::providers::groq
