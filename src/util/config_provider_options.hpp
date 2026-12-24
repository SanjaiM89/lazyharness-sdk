#pragma once

#include <optional>

#include "schema/codec.hpp"

namespace lazycode::util::config_provider_options {

using Json = lazycode::schema::Json;

struct ProviderResult {
  Json settings = Json::object();
  std::optional<Json> headers;
  std::optional<Json> body;
};

struct CompatibleModelResult {
  Json settings = Json::object();
  std::optional<Json> body;
};

ProviderResult provider(const Json &options);
Json model(const Json &options);
CompatibleModelResult compatibleModel(const Json &options);

}  // namespace lazycode::util::config_provider_options
