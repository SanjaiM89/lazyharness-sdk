#include "ai/providers/azure.hpp"

#include <cctype>
#include <map>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/protocols/anthropic_messages.hpp"
#include "ai/protocols/openai_chat.hpp"
#include "ai/protocols/openai_embeddings.hpp"
#include "ai/provider_error.hpp"
#include "ai/route/auth.hpp"
#include "ai/route/endpoint.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::providers::azure {

namespace {

using Json = lazycode::schema::Json;

bool apiKeyIsFalse(const Settings &settings) {
  return settings.apiKey && std::holds_alternative<bool>(*settings.apiKey) &&
         std::get<bool>(*settings.apiKey) == false;
}

std::optional<ApiKeyInput> apiKeyValue(const Settings &settings) {
  if (!settings.apiKey || !std::holds_alternative<ApiKeyInput>(*settings.apiKey)) return std::nullopt;
  return std::get<ApiKeyInput>(*settings.apiKey);
}

std::string trimText(std::string value) {
  size_t start = 0;
  while (start < value.size() && std::isspace(static_cast<unsigned char>(value[start])) != 0) start++;
  size_t end = value.size();
  while (end > start && std::isspace(static_cast<unsigned char>(value[end - 1])) != 0) end--;
  return value.substr(start, end - start);
}

std::optional<std::string> hostnameOf(const std::string &value) {
  if (!route::endpoint::URL::parse(value)) return std::nullopt;
  const auto scheme = value.find("://");
  if (scheme == std::string::npos) return std::nullopt;
  const size_t start = scheme + 3;
  const size_t end = value.find_first_of("/?#", start);
  std::string authority = value.substr(start, end == std::string::npos ? std::string::npos : end - start);
  if (const auto at = authority.rfind('@'); at != std::string::npos) authority = authority.substr(at + 1);
  if (!authority.empty() && authority.front() == '[') {
    const auto close = authority.find(']');
    if (close == std::string::npos) return std::nullopt;
    authority = authority.substr(0, close + 1);
  } else if (const auto colon = authority.rfind(':'); colon != std::string::npos) {
    authority = authority.substr(0, colon);
  }
  for (auto &character : authority) {
    character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  }
  return authority;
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

route::auth::Definition azureKey(const Settings &settings, const std::string &header) {
  const route::auth::ApiKey format = route::auth::apiKey({"AZURE_OPENAI_API_KEY"}, header);
  const auto send = [format](const route::auth::Credential &credential) {
    return route::auth::remove("authorization").andThen(route::auth::fromApiKey(format, credential));
  };
  if (apiKeyIsFalse(settings)) return route::auth::withKey(route::auth::none(), send);
  const route::auth::Definition loaded = route::auth::fromAuthentication(
      std::optional<route::auth::Authentication>(route::auth::Authentication(format)), apiKeyValue(settings));
  return route::auth::remove("authorization").andThen(loaded);
}

struct HostSettings {
  std::optional<std::string> resourceName;
  std::optional<std::string> baseURL;
  std::string apiVersion = "v1";
  std::map<std::string, std::string> queryParams;
  bool useDeploymentBasedUrls = false;
};

std::optional<schema::AIError> applyConfig(const Settings &settings, Settings &cleaned, HostSettings &host) {
  host.baseURL = settings.baseURL;
  cleaned.baseURL.reset();
  if (cleaned.extra.is_object()) {
    Json extra = cleaned.extra;
    if (const auto found = extra.find("resourceName"); found != extra.end()) {
      if (found->is_string()) host.resourceName = found->get<std::string>();
      extra.erase("resourceName");
    }
    if (const auto found = extra.find("apiVersion"); found != extra.end()) {
      if (found->is_string()) host.apiVersion = found->get<std::string>();
      extra.erase("apiVersion");
    }
    if (const auto found = extra.find("queryParams"); found != extra.end()) {
      if (const auto params = stringRecord(*found)) host.queryParams = *params;
      extra.erase("queryParams");
    }
    if (const auto found = extra.find("useDeploymentBasedUrls"); found != extra.end()) {
      if (found->is_boolean()) host.useDeploymentBasedUrls = found->get<bool>();
      extra.erase("useDeploymentBasedUrls");
    }
    cleaned.extra = std::move(extra);
  }
  if (host.resourceName) host.resourceName = trimText(*host.resourceName);
  if (!host.baseURL && !host.resourceName) {
    return provider_error::configurationError("azure", "Azure requires resourceName or baseURL");
  }
  return std::nullopt;
}

lazycode::Result<provider::Provider, schema::AIError> build(const Settings &rawSettings) {
  using Outcome = lazycode::Result<provider::Provider, schema::AIError>;
  Settings cleaned = rawSettings;
  HostSettings host;
  if (const auto error = applyConfig(rawSettings, cleaned, host)) return Outcome::err(*error);

  const std::string root = host.baseURL ? route::endpoint::trimBaseUrl(*host.baseURL)
                                        : "https://" + *host.resourceName + ".openai.azure.com/openai";
  std::optional<std::string> hostName;
  if (host.baseURL) hostName = hostnameOf(*host.baseURL);
  const std::string azureSuffix = ".openai.azure.com";
  const bool azureHost =
      hostName && hostName->size() >= azureSuffix.size() &&
      hostName->compare(hostName->size() - azureSuffix.size(), azureSuffix.size(), azureSuffix) == 0;
  const bool proxy = host.baseURL && !azureHost;

  std::map<std::string, std::string> fullQuery{{"api-version", host.apiVersion}};
  for (const auto &[key, value] : host.queryParams) fullQuery[key] = value;

  api::BaseURL baseURL;
  std::map<std::string, std::string> query;
  if (host.useDeploymentBasedUrls) {
    baseURL = api::BaseURL([root](const std::string &modelID) -> std::optional<std::string> {
      return root + "/deployments/" + modelID;
    });
    query = fullQuery;
  } else if (proxy) {
    baseURL = api::BaseURL(root);
    query = host.queryParams;
  } else {
    baseURL = api::BaseURL(root + "/v1");
    query = fullQuery;
  }

  const route::auth::Definition auth = azureKey(rawSettings, "api-key");
  const std::optional<route::auth::Authentication> authentication = route::auth::Authentication(auth);

  api::LanguageApi language = protocols::openai_chat::api();
  language.host.baseURL = baseURL;
  api::LanguageSettings languagePatch;
  languagePatch.query = query;
  languagePatch.auth = authentication;
  schema::Capabilities capabilities;
  schema::Capabilities::Cache cache;
  cache.affinity = true;
  capabilities.cache = cache;
  languagePatch.capabilities = api::ByModel<schema::Capabilities>(capabilities);
  api::LanguageApi chat = api::withLanguage(std::move(language), languagePatch);

  api::EmbeddingApi embedding = protocols::openai_embeddings::api();
  embedding.host.baseURL = baseURL;
  api::EmbeddingSettings embeddingPatch;
  embeddingPatch.query = query;
  embeddingPatch.auth = authentication;
  embedding = api::withEmbedding(std::move(embedding), embeddingPatch);

  // Claude on Foundry's Anthropic Messages under the resource's
  // `services.ai.azure.com` host; it takes the key as `x-api-key` and rejects
  // `api-key`.
  const std::string messagesBase =
      host.baseURL ? route::endpoint::trimBaseUrl(*host.baseURL)
                   : "https://" + *host.resourceName + ".services.ai.azure.com/anthropic/v1";
  const route::auth::Definition messagesAuth = azureKey(rawSettings, "x-api-key");
  api::LanguageApi messages = protocols::anthropic_messages::api();
  api::LanguageSettings messagesPatch;
  messagesPatch.baseURL = messagesBase;
  messagesPatch.query = host.queryParams;
  messagesPatch.auth = route::auth::Authentication(messagesAuth);
  messages = api::withLanguage(std::move(messages), messagesPatch);

  provider::Input input;
  input.id = "azure";
  input.apis.byKind[api::Kind::language] = {chat, messages};
  input.apis.byKind[api::Kind::embedding] = {embedding};
  auto factory = provider::make(std::move(input));
  if (!factory) return Outcome::err(factory.error());
  return factory.value()(cleaned);
}

}  // namespace

lazycode::Result<provider::Factory, schema::AIError> declaration() {
  return provider::Factory([](const Settings &settings) { return build(settings); });
}

lazycode::Result<provider::Provider, schema::AIError> azure(const Settings &settings) {
  return build(settings);
}

lazycode::Result<model::Model, schema::AIError> model(const std::string &modelID, const Settings &settings) {
  auto built = azure(settings);
  if (!built) return decltype(model(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings);
}

lazycode::Result<model::Model, schema::AIError> chatModel(const std::string &modelID, const Settings &settings) {
  auto built = azure(settings);
  if (!built) return decltype(chatModel(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings,
                              std::string("chat-completions"));
}

lazycode::Result<model::Model, schema::AIError> embeddingsModel(const std::string &modelID,
                                                                const Settings &settings) {
  auto built = azure(settings);
  if (!built) return decltype(embeddingsModel(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings,
                              std::string("openai-embeddings"));
}

lazycode::Result<model::Model, schema::AIError> messagesModel(const std::string &modelID, const Settings &settings) {
  auto built = azure(settings);
  if (!built) return decltype(messagesModel(modelID, settings))::err(built.error());
  return provider::entrypoint([built](const provider::Settings &) { return built; }, modelID, settings,
                              std::string("messages"));
}

}  // namespace lazycode::ai::providers::azure
