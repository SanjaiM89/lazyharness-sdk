#pragma once

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::ai::provider_plugin::attribution {

using Json = lazycode::schema::Json;

// A provider whose endpoints expect OpenCode's attribution headers.
struct Rule {
  std::string id;
  // The endpoint package and, when given, the exact base URL that receive the
  // headers.
  std::string package;
  std::optional<std::string> baseURL;
  std::map<std::string, std::string> headers;
  // Headers only filled in: a value the user configured stays. `all` keeps
  // every configured header from the rule; otherwise the listed keys do.
  bool userWinsAll = false;
  std::vector<std::string> userWins;
  // Stamps only a provider with a configured integration, and only while it
  // is active.
  bool configuredOnly = false;
  bool activeOnly = false;
};

// The fields of a provider the attribution transforms read and edit.
struct Provider {
  std::string id;
  std::optional<std::string> package;
  std::optional<std::string> activation;
  Json settings = Json::object();
  std::optional<std::map<std::string, std::string>> headers;

  bool operator==(const Provider &) const = default;
};

// The provider catalog the plugins transform.
struct Catalog {
  std::map<std::string, Provider> providers;
};

const Rule &cerebrasRule();
const Rule &kiloRule();
const Rule &llmgatewayRule();
const Rule &nvidiaRule();
const Rule &zenmuxRule();

// Merges a rule's headers over the provider's current headers. Values the rule
// lets the user win keep an existing entry; every other rule header is set.
std::map<std::string, std::string> stamp(const Rule &rule,
                                         const std::optional<std::map<std::string, std::string>> &current);

// Applies one attribution plugin to a provider catalog. `configured` is the
// set of configured integration IDs; it is read only by configuredOnly rules.
void apply(const Rule &rule, Catalog &catalog,
           const std::set<std::string> &configured = {});

void applyCerebras(Catalog &catalog);
void applyKilo(Catalog &catalog);
void applyLLMGateway(Catalog &catalog, const std::set<std::string> &configured);
void applyNvidia(Catalog &catalog);
void applyZenmux(Catalog &catalog);

// The provider plugin IDs registered by the port so far. The full upstream
// ProviderPlugins registry includes other provider plugins that are not yet
// ported.
const std::vector<std::string> &registeredPluginIds();

}  // namespace lazycode::ai::provider_plugin::attribution
