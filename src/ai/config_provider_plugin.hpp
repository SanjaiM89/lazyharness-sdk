#pragma once

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "schema/config/integration.hpp"
#include "schema/config/model.hpp"
#include "schema/config/provider.hpp"
#include "schema/model.hpp"
#include "schema/plugin_effect.hpp"
#include "schema/provider.hpp"

// Pure helpers for packages/core/src/config/plugin/provider.ts. The Effect
// plugin runtime that observes config entries and supplies the editors remains
// unported.
namespace lazycode::ai::config_provider_plugin {

namespace ls = ::lazycode::schema;

using Entry = ls::config::integration::Entry;
using Entries = std::vector<Entry>;

// Config documents apply provider plugins; integration documents are applied
// by their own plugin through integrate() at an earlier provider chain point.
std::vector<std::pair<std::string, ls::config::provider::Info>> configuredProviders(
    const Entries &entries);

// Adds the key/env integration methods and names for configured providers.
// A provider naming an identity only touches an existing integration.
void applyIntegrations(const Entries &entries, ls::plugin_effect::IntegrationEditor &integrations);

struct ModelDefinition {
  bool inherit = false;
  std::optional<ls::model::Info> base;

  bool operator==(const ModelDefinition &) const = default;
};

struct ProviderSource {
  ls::config::provider::Info item;
  std::string providerID;
  std::map<std::string, ModelDefinition> models;
};

struct Sources {
  std::optional<ls::config::model::Selection> defaultModel;
  std::vector<ProviderSource> models;
};

// Applies configured providers and seeds inherited model aliases into the
// provider editor. Returns the bindings consumed later by applyModels().
Sources applyProviders(const Entries &entries, ls::plugin_effect::ProviderEditor &providers);

// Applies configured model overrides, default selection and variant rules.
void applyModels(const Sources &sources, ls::plugin_effect::ModelEditor &models);

// Applies an integration document's providers and binds the resulting
// definitions to the document's connection.
void integrate(ls::plugin_effect::ProviderEditor &providers,
               const ls::config::integration::Document &document);

}  // namespace lazycode::ai::config_provider_plugin
