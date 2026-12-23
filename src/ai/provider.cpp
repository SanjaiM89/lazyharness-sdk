#include "ai/provider.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

#include "ai/api_internal.hpp"
#include "ai/provider_error.hpp"
#include "ai/schema/errors.hpp"

namespace lazycode::ai::provider {
namespace {

using lazycode::Result;

schema::AIError unsupported(const Input &input, api::Kind kind, const std::optional<std::string> &name) {
  schema::Unsupported reason;
  reason.message = (input.name.value_or(input.id)) + " serves no " + std::string(api::toString(kind)) + " API" +
                   (name ? " named " + *name : "");
  reason.operation = std::string(api::toString(kind));
  reason.provider = input.id;
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
}

bool apiKeyIsFalse(const Settings &settings) {
  return settings.apiKey && std::holds_alternative<bool>(*settings.apiKey) &&
         std::get<bool>(*settings.apiKey) == false;
}

// An explicit key, unless it is empty: an empty key reads the environment
// instead, as no key does.
std::optional<auth_source::Source> keySource(const std::optional<ApiKeySetting> &apiKey) {
  if (!apiKey || std::holds_alternative<bool>(*apiKey) || std::holds_alternative<std::monostate>(*apiKey)) {
    return std::nullopt;
  }
  const auto &key = std::get<ApiKeyInput>(*apiKey);
  if (secretValue(key).empty()) return std::nullopt;
  auth_source::Source source;
  source.type = auth_source::Source::Type::key;
  source.key = std::holds_alternative<std::string>(key) ? Secret::make(std::get<std::string>(key))
                                                       : std::get<Secret>(key);
  return source;
}

// The credential each API's models get from one provider call: the
// `authToken` or `apiKey` setting, else the API's environment variables. An
// API whose auth is a definition (signing, OAuth) keeps it.
auth_source::Source credential(const Input &input, const Settings &settings,
                               const std::optional<route::auth::Authentication> &auth) {
  if (input.auth && input.auth->authToken == true && settings.authToken) {
    return auth_source::custom(route::auth::bearer(*settings.authToken));
  }
  if (auth && !route::auth::isApiKey(*auth)) return auth_source::sourceOf(auth);
  if (apiKeyIsFalse(settings)) return auth_source::Source{};
  if (const auto key = keySource(settings.apiKey)) return *key;
  if (!auth) return auth_source::Source{};
  return auth_source::sourceOf(auth);
}

Input identify(Input input, Settings &settings) {
  if (!settings.provider) return input;
  const std::string named = *settings.provider;
  settings.provider.reset();
  if (input.idFromSettings) input.id = named;
  return input;
}

Result<api::AnyApi, schema::AIError> select(const Input &input, api::Kind kind,
                                           const std::optional<std::string> &name) {
  const auto apis = input.apis.of(kind);
  std::optional<api::AnyApi> selected;
  if (name) {
    const auto found = std::find_if(apis.begin(), apis.end(),
                                    [&name](const api::AnyApi &item) { return api::nameOf(item) == *name; });
    if (found != apis.end()) selected = *found;
  } else if (!apis.empty()) {
    selected = apis.front();
  }
  if (!selected) return Result<api::AnyApi, schema::AIError>::err(unsupported(input, kind, name));
  return Result<api::AnyApi, schema::AIError>::ok(std::move(*selected));
}

// Generated catalog data, trusted as a definition.
std::optional<Definition> bundled(const std::optional<Json> &catalog, const std::vector<api::AnyApi> &apis,
                                  const std::string &modelID) {
  if (!catalog || !catalog->is_object()) return std::nullopt;
  for (const auto &item : apis) {
    const std::string &name = api::nameOf(item);
    const auto foundApi = catalog->find(name);
    if (foundApi == catalog->end() || !foundApi->is_object()) continue;
    const auto foundModel = foundApi->find(modelID);
    if (foundModel == foundApi->end() || !foundModel->is_object()) continue;
    // The catalog's per-model facts are applied once their schema codecs
    // land; the model list and default API selection already read the entry.
    Definition definition;
    definition.api = name;
    return definition;
  }
  return std::nullopt;
}

Json mergedNative(const Settings &settings) {
  Json native = settings.extra;
  if (settings.providerOptions && settings.providerOptions->is_object()) {
    native = schema::mergeJsonRecords({native, settings.providerOptions}).value_or(Json::object());
  }
  if (settings.native && settings.native->is_object()) {
    native = schema::mergeJsonRecords({native, settings.native}).value_or(Json::object());
  }
  return native;
}

schema::ModelOptions deploymentOptions(const schema::RequestOptions &options) {
  schema::ModelOptions out;
  out.http = options.http;
  out.native = options.native;
  return out;
}

}  // namespace

std::vector<api::AnyApi> Apis::all() const {
  std::vector<api::AnyApi> out;
  for (const auto &[kind, items] : byKind) {
    for (const auto &item : items) out.push_back(item);
  }
  return out;
}

std::vector<api::AnyApi> Apis::of(api::Kind kind) const {
  const auto found = byKind.find(kind);
  return found == byKind.end() ? std::vector<api::AnyApi>{} : found->second;
}

Result<Factory, schema::AIError> make(Input declared) {
  using Outcome = Result<Factory, schema::AIError>;
  std::set<std::string> seen;
  for (const auto &item : declared.apis.all()) {
    const std::string &name = api::nameOf(item);
    if (!seen.insert(name).second) {
      schema::ProviderConfiguration reason;
      reason.provider = declared.id;
      reason.message = declared.name.value_or(declared.id) + " defines duplicate API name \"" + name + "\"";
      return Outcome::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }
  }

  const Input base = declared;
  Factory factory = [base](const Settings &rawSettings) -> Result<Provider, schema::AIError> {
    using Built = Result<Provider, schema::AIError>;
    Settings settings = rawSettings;
    const Input input = identify(base, settings);

    const auto build = [input, settings](api::Kind kind, const std::string &modelID,
                                        const std::optional<Definition> &given)
        -> Result<model::Model, schema::AIError> {
      using ModelResult = Result<model::Model, schema::AIError>;
      const auto definition =
          given ? given : bundled(input.catalog, input.apis.of(kind), modelID);
      const auto selected = select(input, kind, definition ? definition->api : std::nullopt);
      if (!selected) return ModelResult::err(selected.error());
      const auto auth = credential(input, settings, std::visit(
                                                        [](const auto &item) { return item.auth; },
                                                        *selected));

      // The connection the API is bound to.
      std::optional<std::string> connectionBase;
      if (input.requireBaseURL) {
        if (!settings.baseURL) {
          return ModelResult::err(
              provider_error::configurationError(input.id, input.name.value_or(input.id) + " providers require a baseURL"));
        }
        connectionBase = settings.baseURL;
      } else {
        const auto apiBase = std::visit(
            [&modelID](const auto &item) { return api::baseURL(item.host.baseURL, modelID); }, *selected);
        const auto providerBase = api::baseURL(input.baseURL, modelID);
        connectionBase = settings.baseURL ? settings.baseURL : (apiBase ? apiBase : providerBase);
      }
      if (settings.apiKey && !std::holds_alternative<bool>(*settings.apiKey) && settings.authToken) {
        return ModelResult::err(
            provider_error::configurationError(input.id, input.name.value_or(input.id) + " apiKey cannot be combined with authToken"));
      }

      // Provider options: every key the provider did not read, plus native.
      const Json native = mergedNative(settings);
      schema::HttpOptions http;
      if (settings.headers) http.headers = settings.headers;
      if (settings.body) http.body = settings.body;
      const bool hasHttp = settings.headers.has_value() || settings.body.has_value();
      std::vector<std::optional<schema::RequestOptions>> layers;
      if (hasHttp) {
        schema::RequestOptions layer;
        layer.http = http;
        layers.push_back(layer);
      }
      if (!native.empty()) {
        schema::RequestOptions layer;
        layer.native = native;
        layers.push_back(layer);
      }
      const schema::RequestOptions options = schema::mergeRequestOptions(layers).value_or(schema::RequestOptions{});

      model::Model out;
      out.kind = kind;
      out.id = modelID;
      out.provider = input.id;
      out.auth = auth;

      if (kind == api::Kind::language) {
        const auto &api = std::get<api::LanguageApi>(*selected);
        api::LanguageSettings patch;
        patch.baseURL = connectionBase;
        patch.auth = std::visit([](const auto &item) { return item.auth; }, *selected);
        patch.metadataKey = input.metadataKey;
        const api::LanguageApi bound = api::withLanguage(api, patch);
        model::LanguageFields fields;
        fields.api = api_internal::view(bound, modelID);
        fields.options = schema::mergeRequestOptions({bound.options, options});
        fields.capabilities = schema::mergeCapabilities(
            {bound.capabilities, definition ? definition->capabilities : std::nullopt});
        if (bound.compatibility || (definition && definition->compatibility)) {
          schema::LanguageModelCompatibility compatibility = bound.compatibility.value_or(
              schema::LanguageModelCompatibility{});
          if (definition && definition->compatibility) {
            const auto merged =
                api::mergeCompatibility(compatibility, definition->compatibility);
            if (merged) compatibility = *merged;
          }
          fields.compatibility = compatibility;
        }
        if (definition) {
          fields.limits = definition->limits;
          fields.cost = definition->cost;
          fields.modalities = definition->modalities;
        }
        out.language = std::move(fields);
        return ModelResult::ok(std::move(out));
      }

      model::Deployment deployment;
      switch (kind) {
        case api::Kind::decision: {
          auto api = std::get<api::DecisionApi>(*selected);
          api::DecisionSettings patch;
          patch.baseURL = connectionBase;
          patch.metadataKey = input.metadataKey;
          patch.headers = settings.headers;
          auto bound = api::withDecision(api, patch);
          deployment.api = std::move(bound);
          break;
        }
        case api::Kind::embedding: {
          auto api = std::get<api::EmbeddingApi>(*selected);
          api::EmbeddingSettings patch;
          patch.baseURL = connectionBase;
          patch.metadataKey = input.metadataKey;
          patch.headers = settings.headers;
          auto bound = api::withEmbedding(api, patch);
          deployment.api = std::move(bound);
          break;
        }
        default: {
          auto api = std::get<api::MediaApi>(*selected);
          api::MediaSettings patch;
          patch.baseURL = connectionBase;
          patch.metadataKey = input.metadataKey;
          patch.headers = settings.headers;
          auto bound = api::withMedia(api, patch);
          deployment.api = std::move(bound);
          break;
        }
      }
      deployment.options = deploymentOptions(options);
      out.deployment = std::move(deployment);
      return ModelResult::ok(std::move(out));
    };

    Provider provider;
    provider.id = input.id;
    provider.apis = input.apis;
    provider.build = build;
    if (input.catalog && input.catalog->is_object()) {
      std::set<std::string> models;
      for (const auto &[name, entries] : input.catalog->items()) {
        if (!entries.is_object()) continue;
        for (const auto &[modelID, definition] : entries.items()) models.insert(modelID);
      }
      provider.models.assign(models.begin(), models.end());
    }
    return Built::ok(std::move(provider));
  };
  return Outcome::ok(std::move(factory));
}

}  // namespace lazycode::ai::provider
