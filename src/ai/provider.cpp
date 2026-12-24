#include "ai/provider.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <string>
#include <utility>

#include "ai/api_internal.hpp"
#include "ai/provider_error.hpp"
#include "ai/schema/errors.hpp"

namespace lazycode::ai::provider {
namespace {

using lazycode::Result;

Definition decodeDefinition(const Json &entry, const std::string &apiName);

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
    return decodeDefinition(*foundModel, name);
  }
  return std::nullopt;
}

const Json *fieldAt(const Json &object, const char *key) {
  if (!object.is_object()) return nullptr;
  const auto found = object.find(key);
  return found == object.end() ? nullptr : &*found;
}

std::optional<bool> boolAt(const Json &object, const char *key) {
  const Json *value = fieldAt(object, key);
  if (value == nullptr || !value->is_boolean()) return std::nullopt;
  return value->get<bool>();
}

std::optional<double> numberAt(const Json &object, const char *key) {
  const Json *value = fieldAt(object, key);
  if (value == nullptr || !value->is_number()) return std::nullopt;
  return value->get<double>();
}

std::optional<std::string> stringAt(const Json &object, const char *key) {
  const Json *value = fieldAt(object, key);
  if (value == nullptr || !value->is_string()) return std::nullopt;
  return value->get<std::string>();
}

std::optional<std::vector<std::string>> stringArrayAt(const Json &object, const char *key) {
  const Json *value = fieldAt(object, key);
  if (value == nullptr || !value->is_array()) return std::nullopt;
  std::vector<std::string> out;
  for (const auto &item : *value) {
    if (!item.is_string()) return std::nullopt;
    out.push_back(item.get<std::string>());
  }
  return out;
}

std::optional<schema::Capabilities::CacheImplicit> decodeImplicitCache(const Json &value) {
  if (value.is_boolean()) return std::nullopt;
  if (!value.is_object()) return std::nullopt;
  schema::Capabilities::CacheImplicit out;
  out.ttl = stringArrayAt(value, "ttl");
  out.minTokens = numberAt(value, "minTokens");
  return out;
}

std::optional<schema::Capabilities::CacheExplicit> decodeExplicitCache(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::Capabilities::CacheExplicit out;
  out.ttl = stringArrayAt(value, "ttl");
  out.maxBreakpoints = numberAt(value, "maxBreakpoints");
  out.targets = stringArrayAt(value, "targets");
  out.minTokens = numberAt(value, "minTokens");
  return out;
}

std::optional<schema::Capabilities> decodeCapabilities(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::Capabilities out;
  bool any = false;

  if (const Json *toolsValue = fieldAt(value, "tools"); toolsValue != nullptr && toolsValue->is_object()) {
    schema::Capabilities::Tools tools;
    tools.supported = boolAt(*toolsValue, "supported");
    tools.strict = boolAt(*toolsValue, "strict");
    tools.choice = stringArrayAt(*toolsValue, "choice");
    tools.search = boolAt(*toolsValue, "search");
    tools.freeform = stringArrayAt(*toolsValue, "freeform");
    tools.updates = stringArrayAt(*toolsValue, "updates");
    tools.async = boolAt(*toolsValue, "async");
    out.tools = std::move(tools);
    any = true;
  }

  if (const Json *reasoningValue = fieldAt(value, "reasoning");
      reasoningValue != nullptr && reasoningValue->is_object()) {
    schema::Capabilities::Reasoning reasoning;
    reasoning.supported = boolAt(*reasoningValue, "supported");
    if (const Json *defaultValue = fieldAt(*reasoningValue, "default");
        defaultValue != nullptr && defaultValue->is_object()) {
      const auto type = stringAt(*defaultValue, "type");
      const Json *defaultSetting = fieldAt(*defaultValue, "value");
      if (type && defaultSetting != nullptr) {
        reasoning.default_ = schema::Capabilities::ReasoningDefault{*type, *defaultSetting};
      }
    }
    reasoning.toggle = boolAt(*reasoningValue, "toggle");
    reasoning.effort = stringArrayAt(*reasoningValue, "effort");
    if (const Json *budgetValue = fieldAt(*reasoningValue, "budget");
        budgetValue != nullptr && budgetValue->is_object()) {
      schema::Capabilities::ReasoningBudget budget;
      budget.min = numberAt(*budgetValue, "min");
      budget.max = numberAt(*budgetValue, "max");
      reasoning.budget = budget;
    }
    reasoning.updates = boolAt(*reasoningValue, "updates");
    reasoning.blockBinding = boolAt(*reasoningValue, "blockBinding");
    out.reasoning = std::move(reasoning);
    any = true;
  }

  if (const Json *cacheValue = fieldAt(value, "cache")) {
    if (cacheValue->is_boolean() && !cacheValue->get<bool>()) {
      out.cache = std::variant<bool, schema::Capabilities::Cache>(false);
      any = true;
    } else if (cacheValue->is_object()) {
      schema::Capabilities::Cache cache;
      if (const Json *implicit = fieldAt(*cacheValue, "implicit")) {
        if (implicit->is_boolean()) {
          if (implicit->get<bool>()) cache.implicit = std::variant<bool, schema::Capabilities::CacheImplicit>(true);
        } else if (const auto decoded = decodeImplicitCache(*implicit)) {
          cache.implicit = *decoded;
        }
      }
      cache.affinity = boolAt(*cacheValue, "affinity");
      if (const Json *explicitValue = fieldAt(*cacheValue, "explicit")) {
        if (explicitValue->is_boolean()) {
          if (explicitValue->get<bool>()) {
            cache.explicit_ = std::variant<bool, schema::Capabilities::CacheExplicit>(true);
          }
        } else if (const auto decoded = decodeExplicitCache(*explicitValue)) {
          cache.explicit_ = *decoded;
        }
      }
      cache.policy = boolAt(*cacheValue, "policy");
      out.cache = std::move(cache);
      any = true;
    }
  }

  const auto booleanCapability = [&](const char *key, std::optional<bool> &target) {
    if (const auto parsed = boolAt(value, key)) {
      target = parsed;
      any = true;
    }
  };
  booleanCapability("structuredOutput", out.structuredOutput);
  booleanCapability("temperature", out.temperature);
  booleanCapability("topP", out.topP);
  booleanCapability("topK", out.topK);
  booleanCapability("systemUpdates", out.systemUpdates);
  booleanCapability("store", out.store);
  booleanCapability("streamUsage", out.streamUsage);
  if (const auto serviceTier = stringArrayAt(value, "serviceTier")) {
    out.serviceTier = serviceTier;
    any = true;
  }
  return any ? std::optional<schema::Capabilities>(std::move(out)) : std::nullopt;
}

std::optional<schema::Limits> decodeLimits(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::Limits out;
  out.context = numberAt(value, "context");
  out.input = numberAt(value, "input");
  out.output = numberAt(value, "output");
  if (!out.context && !out.input && !out.output) return std::nullopt;
  return out;
}

long long ttlMilliseconds(std::string_view value) {
  size_t index = 0;
  while (index < value.size() && std::isdigit(static_cast<unsigned char>(value[index])) != 0) index++;
  if (index == 0) return 0;
  long long amount = 0;
  try {
    amount = std::stoll(std::string(value.substr(0, index)));
  } catch (...) {
    return 0;
  }
  const std::string_view unit = value.substr(index);
  if (unit == "ms") return amount;
  if (unit == "s") return amount * 1000LL;
  if (unit == "m") return amount * 60LL * 1000LL;
  if (unit == "h") return amount * 60LL * 60LL * 1000LL;
  if (unit == "d") return amount * 24LL * 60LL * 60LL * 1000LL;
  return 0;
}

std::optional<schema::CachePrices> decodeCachePrices(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::CachePrices out;
  out.read = numberAt(value, "read");
  out.storage = numberAt(value, "storage");
  if (const Json *write = fieldAt(value, "write")) {
    if (write->is_number()) {
      out.write = write->get<double>();
    } else if (write->is_object()) {
      std::vector<std::pair<std::string, double>> lifetimes;
      for (const auto &[ttl, price] : write->items()) {
        if (!price.is_number()) continue;
        lifetimes.emplace_back(ttl, price.get<double>());
      }
      // Catalog files list cache lifetimes shortest first, and the first is
      // the fallback when a request names no lifetime. JSON objects sort keys,
      // so restore that order by duration.
      std::stable_sort(lifetimes.begin(), lifetimes.end(), [](const auto &left, const auto &right) {
        const long long l = ttlMilliseconds(left.first);
        const long long r = ttlMilliseconds(right.first);
        if (l != r) return l < r;
        return left.first < right.first;
      });
      out.write = std::move(lifetimes);
    }
  }
  if (!out.read && !out.write && !out.storage) return std::nullopt;
  return out;
}

std::optional<schema::InputPrices> decodeInputPrices(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::InputPrices out;
  out.price = numberAt(value, "price").value_or(0);
  if (const Json *cache = fieldAt(value, "cache"); cache != nullptr && cache->is_object()) {
    out.cache = decodeCachePrices(*cache);
    if (const Json *explicitValue = fieldAt(*cache, "explicit"); explicitValue != nullptr) {
      out.explicit_ = decodeCachePrices(*explicitValue);
    }
  }
  out.unit = stringAt(value, "unit");
  if (const Json *overrides = fieldAt(value, "overrides"); overrides != nullptr && overrides->is_array()) {
    out.overrides = *overrides;
  }
  return out;
}

std::optional<schema::OutputPrices> decodeOutputPrices(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::OutputPrices out;
  out.price = numberAt(value, "price").value_or(0);
  out.reasoning = numberAt(value, "reasoning");
  out.unit = stringAt(value, "unit");
  if (const Json *overrides = fieldAt(value, "overrides"); overrides != nullptr && overrides->is_array()) {
    out.overrides = *overrides;
  }
  return out;
}

std::optional<schema::ModalityCost> decodeModalityCost(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::ModalityCost out;
  if (const Json *input = fieldAt(value, "input"); input != nullptr && input->is_object()) {
    out.input = decodeInputPrices(*input);
  }
  if (const Json *output = fieldAt(value, "output"); output != nullptr && output->is_object()) {
    out.output = decodeOutputPrices(*output);
  }
  if (!out.input && !out.output) return std::nullopt;
  return out;
}

std::optional<schema::Cost> decodeCost(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::Cost out;
  if (const Json *text = fieldAt(value, "text"); text != nullptr) out.text = decodeModalityCost(*text);
  if (const Json *image = fieldAt(value, "image"); image != nullptr) out.image = decodeModalityCost(*image);
  if (const Json *audio = fieldAt(value, "audio"); audio != nullptr) out.audio = decodeModalityCost(*audio);
  if (const Json *video = fieldAt(value, "video"); video != nullptr) out.video = decodeModalityCost(*video);
  if (const Json *webSearch = fieldAt(value, "webSearch");
      webSearch != nullptr && webSearch->is_object()) {
    out.webSearch = *webSearch;
  }
  if (const Json *multipliers = fieldAt(value, "multipliers");
      multipliers != nullptr && multipliers->is_array()) {
    out.multipliers = *multipliers;
  }
  if (!out.text && !out.image && !out.audio && !out.video && !out.webSearch && !out.multipliers) {
    return std::nullopt;
  }
  return out;
}

std::optional<schema::Modalities> decodeModalities(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  const auto input = stringArrayAt(value, "input");
  const auto output = stringArrayAt(value, "output");
  if (!input || !output) return std::nullopt;
  schema::Modalities out;
  out.input = *input;
  out.output = *output;
  return out;
}


std::optional<schema::LanguageModelCompatibility> decodeCompatibility(const Json &value) {
  if (!value.is_object()) return std::nullopt;
  schema::LanguageModelCompatibility out;
  bool any = false;
  if (const auto sanitizer = stringAt(value, "sanitizer")) {
    out.sanitizer = schema::sanitizerCompatibilityFromString(*sanitizer);
    any = any || out.sanitizer.has_value();
  }
  if (const auto field = stringAt(value, "reasoningField")) {
    out.reasoningField = field;
    any = true;
  }
  const auto boolean = [&](const char *key, std::optional<bool> &target) {
    if (const auto parsed = boolAt(value, key)) {
      target = parsed;
      any = true;
    }
  };
  boolean("requireReasoning", out.requireReasoning);
  if (const auto maxTokens = stringAt(value, "maxTokensField")) {
    out.maxTokensField = lazycode::schema::model_compatibility::maxTokensFieldFromString(*maxTokens);
    any = any || out.maxTokensField.has_value();
  }
  boolean("requireFinishReason", out.requireFinishReason);
  boolean("requireAssistantAfterTool", out.requireAssistantAfterTool);
  boolean("requireAssistantContent", out.requireAssistantContent);
  boolean("zaiToolStream", out.zaiToolStream);
  boolean("requireSignature", out.requireSignature);
  return any ? std::optional<schema::LanguageModelCompatibility>(std::move(out)) : std::nullopt;
}

Definition decodeDefinition(const Json &entry, const std::string &apiName) {
  Definition out;
  out.api = apiName;
  if (!entry.is_object()) return out;
  if (const Json *capabilities = fieldAt(entry, "capabilities")) out.capabilities = decodeCapabilities(*capabilities);
  if (const Json *compatibility = fieldAt(entry, "compatibility")) out.compatibility = decodeCompatibility(*compatibility);
  if (const Json *limits = fieldAt(entry, "limits")) out.limits = decodeLimits(*limits);
  if (const Json *cost = fieldAt(entry, "cost")) out.cost = decodeCost(*cost);
  if (const Json *modalities = fieldAt(entry, "modalities")) out.modalities = decodeModalities(*modalities);
  return out;
}

schema::AIError unsupported_from_provider(const std::string &providerID, const std::string &operation) {
  schema::Unsupported reason;
  reason.message = providerID + " has no APIs";
  reason.operation = operation;
  reason.provider = providerID;
  return schema::AIError{schema::AIErrorReason{reason}, std::nullopt};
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
      // A model's auth: the API's, else the provider declaration's.
      std::optional<route::auth::Authentication> effectiveAuth =
          std::visit([](const auto &item) { return item.auth; }, *selected);
      if (!effectiveAuth && input.auth) effectiveAuth = route::auth::Authentication(*input.auth);
      const auto auth = credential(input, settings, effectiveAuth);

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
      const bool readsToken = input.auth && input.auth->authToken == true;
      if (readsToken && settings.apiKey && settings.authToken) {
        return ModelResult::err(
            provider_error::configurationError(input.id, input.name.value_or(input.id) + " apiKey cannot be combined with authToken"));
      }

      // Provider options: every key the provider did not read, plus native.
      const Json native = mergedNative(settings);
      schema::HttpOptions http;
      const bool hasHeaders = settings.headers && !settings.headers->empty();
      const bool hasBody = settings.body && !(settings.body->is_object() && settings.body->empty());
      if (hasHeaders) http.headers = settings.headers;
      if (hasBody) http.body = settings.body;
      const bool hasHttp = hasHeaders || hasBody;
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
        patch.auth = effectiveAuth;
        patch.metadataKey = api.host.metadataKey ? api.host.metadataKey
                                                 : (input.metadataKey ? input.metadataKey
                                                                      : std::optional<std::string>(input.id));
        const api::LanguageApi bound = api::withLanguage(api, patch);
        model::LanguageFields fields;
        fields.api = api_internal::view(bound, modelID);
        const auto apiOptions = bound.options ? api::byModel(*bound.options, modelID) : std::nullopt;
        const auto apiCapabilities = bound.capabilities ? api::byModel(*bound.capabilities, modelID) : std::nullopt;
        const auto apiCompatibility = bound.compatibility ? api::byModel(*bound.compatibility, modelID) : std::nullopt;
        fields.options = schema::mergeRequestOptions({apiOptions, options});
        fields.capabilities = schema::mergeCapabilities(
            {apiCapabilities, definition ? definition->capabilities : std::nullopt});
        if (apiCompatibility || (definition && definition->compatibility)) {
          schema::LanguageModelCompatibility compatibility = apiCompatibility.value_or(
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
          patch.auth = effectiveAuth;
          patch.metadataKey = api.host.metadataKey ? api.host.metadataKey
                                                   : (input.metadataKey ? input.metadataKey
                                                                        : std::optional<std::string>(input.id));
          patch.headers = settings.headers;
          auto bound = api::withDecision(api, patch);
          deployment.api = std::move(bound);
          break;
        }
        case api::Kind::embedding: {
          auto api = std::get<api::EmbeddingApi>(*selected);
          api::EmbeddingSettings patch;
          patch.baseURL = connectionBase;
          patch.auth = effectiveAuth;
          patch.metadataKey = api.host.metadataKey ? api.host.metadataKey
                                                   : (input.metadataKey ? input.metadataKey
                                                                        : std::optional<std::string>(input.id));
          patch.headers = settings.headers;
          auto bound = api::withEmbedding(api, patch);
          deployment.api = api_internal::view(bound, modelID);
          break;
        }
        default: {
          auto api = std::get<api::MediaApi>(*selected);
          api::MediaSettings patch;
          patch.baseURL = connectionBase;
          patch.auth = effectiveAuth;
          patch.metadataKey = api.host.metadataKey ? api.host.metadataKey
                                                   : (input.metadataKey ? input.metadataKey
                                                                        : std::optional<std::string>(input.id));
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

Result<model::Model, schema::AIError> entrypoint(const Factory &provider, const std::string &modelID,
                                                 const Settings &settings,
                                                 const std::optional<std::string> &api) {
  using ModelResult = Result<model::Model, schema::AIError>;
  const auto built = provider(settings);
  if (!built) return ModelResult::err(built.error());
  const auto &value = built.value();
  const auto apis = value.apis.all();
  std::optional<api::AnyApi> selected;
  if (api) {
    const auto found = std::find_if(apis.begin(), apis.end(),
                                    [&api](const api::AnyApi &item) { return api::nameOf(item) == *api; });
    if (found != apis.end()) selected = *found;
    if (!selected) {
      schema::Unsupported reason;
      reason.message = value.id + " serves no API named " + *api;
      reason.operation = "model";
      reason.provider = value.id;
      return ModelResult::err(schema::AIError{schema::AIErrorReason{reason}, std::nullopt});
    }
  } else {
    const auto language = std::find_if(apis.begin(), apis.end(), [](const api::AnyApi &item) {
      return api::kindOf(item) == api::Kind::language;
    });
    if (language != apis.end()) selected = *language;
    else if (!apis.empty()) selected = apis.front();
  }
  if (!selected) return ModelResult::err(unsupported_from_provider(value.id, "model"));
  Definition definition;
  definition.api = api::nameOf(*selected);
  return value.build(api::kindOf(*selected), modelID, definition);
}

}  // namespace lazycode::ai::provider
