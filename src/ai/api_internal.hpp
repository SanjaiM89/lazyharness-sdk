#pragma once

#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "ai/route/wire.hpp"

// The record behind a model's API, and the view a model shows of it. The port
// keeps both as one value per kind, so `view` only resolves the base URL.
namespace lazycode::ai::api_internal {

// A per-API default for a model with this ID.
template <class A>
std::optional<A> byModel(const api::ByModel<A> &value, const std::string &modelID) {
  return value.at(modelID);
}

// The API as a model shows it: the base URL resolved for this model.
api::LanguageApi view(const api::LanguageApi &value, const std::string &modelID);
api::MediaApi view(const api::MediaApi &value, const std::string &modelID);
api::DecisionApi view(const api::DecisionApi &value, const std::string &modelID);
api::EmbeddingApi view(const api::EmbeddingApi &value, const std::string &modelID);

// The record behind an API: the API itself in the port.
api::LanguageApi internal(const api::LanguageApi &value);

// Whether a language API came from a function: it has no protocol or
// transport.
bool isCustom(const api::LanguageApi &value);

// The built-in API behind a model, the one with a protocol; nullopt for a
// custom API.
std::optional<api::LanguageWire> httpApi(const model::Model &value);

}  // namespace lazycode::ai::api_internal
