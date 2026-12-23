#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>

#include "ai/api.hpp"
#include "ai/model.hpp"
#include "schema/codec.hpp"

// Package-path shapes: flat serializable settings, and the `model` export a
// provider package offers. The type-level generics collapse to concrete types.
namespace lazycode::ai::provider_package {

// Flat, serializable settings for `model(modelID, settings)`. Every key the
// provider does not read is a request option for the route's protocol.
struct Settings {
  std::optional<std::string> baseURL;
  std::optional<std::map<std::string, std::string>> headers;
  std::optional<lazycode::schema::Json> body;
  // Every other key the caller passed.
  lazycode::schema::Json extra = lazycode::schema::Json::object();
};

// A provider's `model` export: the model for an ID and its settings.
using Model = std::function<model::Model(const std::string &modelID, const Settings &settings)>;

// A provider package path's model definition.
struct Definition {
  Model model;
};

}  // namespace lazycode::ai::provider_package
