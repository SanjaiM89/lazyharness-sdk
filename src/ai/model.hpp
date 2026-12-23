#pragma once

#include <optional>
#include <string>
#include <variant>

#include "ai/api.hpp"
#include "ai/auth_source.hpp"
#include "ai/schema/options.hpp"

// A model on one provider's API, as plain data: what it does (`kind`), its
// IDs, the API it is reached through and what is known about it. Copy one and
// change fields; there is no class to construct.
namespace lazycode::ai::model {

using Kind = api::Kind;

// What a language model carries: its API with the host facts and what is
// known about it.
struct LanguageFields {
  api::LanguageApi api;
  std::optional<schema::RequestOptions> options;
  std::optional<schema::Capabilities> capabilities;
  std::optional<schema::LanguageModelCompatibility> compatibility;
  std::optional<schema::Limits> limits;
  std::optional<schema::Cost> cost;
  std::optional<schema::Modalities> modalities;
};

// The API of a media, decision or embedding model.
using DeploymentApi = std::variant<api::MediaApi, api::DecisionApi, api::EmbeddingApi>;

// What a media, decision or embedding model carries: its API and deployment
// defaults (plus, for decisions, how the host takes media).
struct Deployment {
  DeploymentApi api;
  std::optional<schema::ModelOptions> options;
  std::optional<api::DecisionModelCompatibility> compatibility;
};

// One record for every kind; `kind` says which fields are meaningful.
struct Model {
  Kind kind = Kind::language;
  std::string id;
  std::string provider;
  // The provider's credential, shared by every model it builds. A request's
  // own `apiKey` wins.
  auth_source::Source auth;
  // Language models only.
  std::optional<LanguageFields> language;
  // Media, decision and embedding models only.
  std::optional<Deployment> deployment;
};

// Whether `value` is a model of `kind`: the kind matches and the fields that
// kind carries are present on an API of that kind.
bool isModel(const Model &value, Kind kind);

}  // namespace lazycode::ai::model
