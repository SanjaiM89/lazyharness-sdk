#include "ai/providers/openai.hpp"

#include <map>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/openai_embeddings.hpp"
#include "ai/providers/catalog/openai.hpp"
#include "ai/providers/openai_options.hpp"
#include "ai/route/auth.hpp"
#include "ai/schema/options.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::providers::openai {

namespace {

using Json = lazycode::schema::Json;

std::optional<std::string> stringValue(const Json &value) {
  if (!value.is_string()) return std::nullopt;
  return value.get<std::string>();
}

std::optional<std::map<std::string, std::string>> stringRecord(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  std::map<std::string, std::string> out;
  for (const auto &[key, item] : value.items()) {
    if (!item.is_string()) return std::nullopt;
    out[key] = item.get<std::string>();
  }
  return out;
}

std::optional<schema::Capabilities> catalogCapabilities(const std::string &modelID) {
  const Json &catalog = catalog::openai();
  for (const char *apiName : {"responses", "chat-completions"}) {
    const auto apiEntry = catalog.find(apiName);
    if (apiEntry == catalog.end() || !apiEntry->is_object()) continue;
    const auto modelEntry = apiEntry->find(modelID);
    if (modelEntry == apiEntry->end() || !modelEntry->is_object()) continue;
    const auto capabilities = modelEntry->find("capabilities");
    if (capabilities == modelEntry->end()) return std::nullopt;
    // The catalog's capabilities are decoded by the provider layer when a
    // bundled definition is read; for the API default options only the
    // reasoning support flag matters.
    const auto reasoning = capabilities->find("reasoning");
    if (reasoning == capabilities->end() || !reasoning->is_object()) return std::nullopt;
    const auto supported = reasoning->find("supported");
    if (supported == reasoning->end() || !supported->is_boolean()) return std::nullopt;
    schema::Capabilities out;
    schema::Capabilities::Reasoning value;
    value.supported = supported->get<bool>();
    out.reasoning = value;
    return out;
  }
  return std::nullopt;
}

api::LanguageApi chatApi(const std::optional<api::StringRecord> &query) {
  api::LanguageApi out = protocols::openai_chat::api();
  api::LanguageSettings patch;
  if (query) patch.query = query;

  schema::Capabilities capabilities;
  schema::Capabilities::Cache cache;
  cache.affinity = true;
  capabilities.cache = cache;
  patch.capabilities = api::ByModel<schema::Capabilities>(capabilities);
  patch.options = api::ByModel<schema::RequestOptions>(
      [](const std::string &modelID) -> std::optional<schema::RequestOptions> {
        const auto native = openai_options::openAIDefaultOptions(modelID, catalogCapabilities(modelID));
        if (!native) return std::nullopt;
        schema::RequestOptions options;
        options.native = native;
        return options;
      });
  return api::withLanguage(std::move(out), patch);
}

api::EmbeddingApi embeddingApi(const std::optional<api::StringRecord> &query) {
  api::EmbeddingApi out = protocols::openai_embeddings::api();
  api::EmbeddingSettings patch;
  if (query) patch.query = query;
  return api::withEmbedding(std::move(out), patch);
}

lazycode::Result<provider::Factory, schema::AIError> makeFactory(const std::optional<api::StringRecord> &query) {
  provider::Input input;
  input.id = "openai";
  input.baseURL = "https://api.openai.com/v1";
  input.auth = route::auth::apiKey({"OPENAI_API_KEY"});
  input.catalog = catalog::openai();
  input.apis.byKind[api::Kind::language] = {chatApi(query)};
  input.apis.byKind[api::Kind::embedding] = {embeddingApi(query)};
  return provider::make(std::move(input));
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() { return makeFactory(std::nullopt); }

lazycode::Result<provider::Provider, schema::AIError> openai(const Settings &settings) {
  Settings cleaned = settings;
  std::optional<api::StringRecord> query;
  std::map<std::string, std::string> scoped;
  if (cleaned.extra.is_object()) {
    Json extra = cleaned.extra;
    if (const auto found = extra.find("organization"); found != extra.end()) {
      if (const auto value = stringValue(*found)) scoped["OpenAI-Organization"] = *value;
      extra.erase("organization");
    }
    if (const auto found = extra.find("project"); found != extra.end()) {
      if (const auto value = stringValue(*found)) scoped["OpenAI-Project"] = *value;
      extra.erase("project");
    }
    if (const auto found = extra.find("queryParams"); found != extra.end()) {
      if (const auto value = stringRecord(*found)) query = *value;
      extra.erase("queryParams");
    }
    cleaned.extra = std::move(extra);
  }
  if (!scoped.empty()) {
    if (cleaned.headers) {
      for (const auto &[key, value] : *cleaned.headers) scoped[key] = value;
    }
    cleaned.headers = std::move(scoped);
  }

  auto factory = makeFactory(query);
  if (!factory) return decltype(openai(settings))::err(factory.error());
  return factory.value()(cleaned);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto built = openai(settings);
  if (!built) return decltype(model(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings);
}

lazycode::Result<model::Model, schema::AIError> chatModel(const std::string &modelID, const Settings &settings) {
  auto built = openai(settings);
  if (!built) return decltype(chatModel(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings,
                              std::string("chat-completions"));
}

lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                const Settings &settings) {
  auto built = openai(settings);
  if (!built) return decltype(embeddingsModel(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings,
                              std::string("openai-embeddings"));
}

}  // namespace lazycode::ai::providers::openai
