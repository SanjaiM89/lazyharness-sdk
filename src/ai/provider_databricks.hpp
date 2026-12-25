#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::provider_plugin::databricks {

using Json = lazycode::schema::Json;
using EnvLookup = std::function<std::optional<std::string>(const std::string &)>;

struct Provider {
  std::string id;
  std::optional<std::string> package;
  std::optional<std::string> activation;
  Json settings = Json::object();
  std::optional<Json> headers;

  bool operator==(const Provider &) const = default;
};

struct Integration {
  std::string id;
  std::vector<Json> methods;

  bool operator==(const Integration &) const = default;
};

struct Model {
  std::string providerID;
  std::string id;
  std::optional<std::string> modelID;
  Json compatibility = Json::object();

  bool operator==(const Model &) const = default;
};

// The provider, integration and model records the plugin transforms edit.
struct Catalog {
  std::map<std::string, Provider> providers;
  std::map<std::string, Integration> integrations;
  std::vector<Model> models;
};

// Strips a leading http:// or https:// (case-insensitive) and trailing
// slashes. Returns nullopt when no host remains.
std::optional<std::string> normalizeHost(const std::optional<std::string> &raw);

// Replaces ${DATABRICKS_HOST} in the databricks provider's baseURL settings.
void applyProvider(Catalog &catalog, const EnvLookup &env = {});

// Replaces an existing env method on the databricks integration, or appends
// one, with DATABRICKS_TOKEN.
void applyIntegration(Catalog &catalog);

// Gives Claude models served by databricks the anthropic cache format unless
// they already configure one.
void applyModels(Catalog &catalog);

// Applies the Databricks plugin's integration, provider and model transforms.
void applyPlugin(Catalog &catalog, const EnvLookup &env = {});

}  // namespace lazycode::ai::provider_plugin::databricks
