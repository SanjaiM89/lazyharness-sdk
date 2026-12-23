#include "ai/api_internal.hpp"

#include <optional>
#include <utility>

namespace lazycode::ai::api_internal {
namespace {

template <class ApiT>
ApiT resolve(ApiT value, const std::string &modelID) {
  if (!value.host.baseURL) return value;
  // A base URL built from settings or the environment is read here, when the
  // model is made; a thunk that names no host leaves it unset.
  const auto built = api::baseURL(value.host.baseURL, modelID);
  if (built) {
    value.host.baseURL = api::BaseURL(*built);
  } else {
    value.host.baseURL = std::nullopt;
  }
  return value;
}

}  // namespace

api::LanguageApi view(const api::LanguageApi &value, const std::string &modelID) {
  return resolve(value, modelID);
}

api::MediaApi view(const api::MediaApi &value, const std::string &modelID) { return resolve(value, modelID); }

api::DecisionApi view(const api::DecisionApi &value, const std::string &modelID) {
  return resolve(value, modelID);
}

api::EmbeddingApi view(const api::EmbeddingApi &value, const std::string &modelID) {
  return resolve(value, modelID);
}

api::LanguageApi internal(const api::LanguageApi &value) { return value; }

bool isCustom(const api::LanguageApi &value) { return value.wire == nullptr; }

std::optional<api::LanguageWire> httpApi(const model::Model &value) {
  if (!value.language || !value.language->api.wire) return std::nullopt;
  return *value.language->api.wire;
}

}  // namespace lazycode::ai::api_internal
