#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "ai/api.hpp"
#include "ai/auth_source.hpp"
#include "ai/model.hpp"
#include "ai/route/auth.hpp"
#include "ai/schema/options.hpp"
#include "ai/secret.hpp"
#include "schema/codec.hpp"
#include "util/result.hpp"

// Providers: a host serving one or more APIs, and the models it builds from
// them. The port's Model is one record, so each accessor returns it.
namespace lazycode::ai::provider {

using Json = lazycode::schema::Json;

// One model's facts, over what its API knows.
struct Definition {
  std::optional<std::string> api;
  std::optional<schema::Capabilities> capabilities;
  std::optional<schema::LanguageModelCompatibility> compatibility;
  std::optional<schema::Limits> limits;
  std::optional<schema::Cost> cost;
  std::optional<schema::Modalities> modalities;
};

// The `apiKey` setting: unset, an explicit key, or false for no key.
using ApiKeySetting = std::variant<std::monostate, ApiKeyInput, bool>;

// Flat, serializable settings for `build(kind, modelID, settings)`. Every key
// the provider does not read is sent as a provider option.
struct Settings {
  std::optional<ApiKeySetting> apiKey;
  std::optional<ApiKeyInput> authToken;
  std::optional<std::string> baseURL;
  // A `provider` setting naming the host, only read when the provider allows it.
  std::optional<std::string> provider;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<Json> body;
  std::optional<Json> native;
  // The earlier name for `native`.
  std::optional<Json> providerOptions;
  // Every other key the caller passed.
  Json extra = Json::object();
};

// The APIs a provider serves, by kind. The first listed for a kind is that
// kind's default.
struct Apis {
  std::map<api::Kind, std::vector<api::AnyApi>> byKind;

  // Every API the provider serves.
  std::vector<api::AnyApi> all() const;
  // The APIs of one kind, empty when it serves none.
  std::vector<api::AnyApi> of(api::Kind kind) const;
};

// What a provider is declared from.
struct Input {
  std::string id;
  // How configuration errors name the provider; `id` when unset.
  std::optional<std::string> name;
  // Shared by every API that sets none.
  std::optional<api::BaseURL> baseURL;
  // Every API needs the host's URL from settings; falling back to a default
  // host would send this host's key elsewhere.
  bool requireBaseURL = false;
  // Shared by every API that sets none. Omit for a keyless host.
  std::optional<route::auth::ApiKey> auth;
  // `native` namespace, when it differs from `id`.
  std::optional<std::string> metadataKey;
  // A string `provider` setting replaces `id`.
  bool idFromSettings = false;
  Apis apis;
  // Bundled models: API name -> model ID -> definition.
  std::optional<Json> catalog;
};

// A provider value: one build per kind of model, plus the APIs it serves.
struct Provider {
  std::string id;
  Apis apis;
  // The IDs of the models the provider bundles.
  std::vector<std::string> models;

  std::function<lazycode::Result<model::Model, schema::AIError>(api::Kind, const std::string &,
                                                               const std::optional<Definition> &)>
      build;

  lazycode::Result<model::Model, schema::AIError> language(
      const std::string &modelID, const std::optional<Definition> &definition = std::nullopt) const {
    return build(api::Kind::language, modelID, definition);
  }
  lazycode::Result<model::Model, schema::AIError> image(
      const std::string &modelID, const std::optional<Definition> &definition = std::nullopt) const {
    return build(api::Kind::image, modelID, definition);
  }
};

// The provider factory for a declaration: the settings to a provider, or the
// error a duplicate API name or bad setting reports.
using Factory = std::function<lazycode::Result<Provider, schema::AIError>(const Settings &)>;
lazycode::Result<Factory, schema::AIError> make(Input declared);

// The package-path `model(modelID, settings)` helper: build the provider, pick
// the language API (else the first API) or the named API, and build a model
// with an explicit definition so a bundled catalog is never read.
lazycode::Result<model::Model, schema::AIError> entrypoint(
    const Factory &provider, const std::string &modelID, const Settings &settings = {},
    const std::optional<std::string> &api = std::nullopt);

}  // namespace lazycode::ai::provider
