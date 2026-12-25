#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/config.hpp"
#include "schema/provider.hpp"

namespace lazycode::schema::provider_configured {

// Folds the settings every document configures for provider `id` over
// `initial`, deep-merging setting records in config order.
std::optional<provider::Settings> foldSettings(const std::vector<config::Entry> &entries, const std::string &id,
                                               const std::optional<provider::Settings> &initial = std::nullopt);

// The provider's configured `settings.apiKey`, when it is a non-empty string.
std::optional<std::string> configuredAPIKey(const std::optional<provider::Settings> &settings);

// A provider's config across every document, as chat sees it once config's
// plugin applies it: settings and headers merged, `env` lists joined, and the
// canonical, discovery, identity and package the last document names.
struct FoldedProvider {
  std::optional<provider::Settings> settings;
  std::optional<std::map<std::string, std::string>> headers;
  std::vector<std::string> env;
  std::optional<provider::ID> canonical;
  std::optional<config::provider::Discovery> discovery;
  std::optional<std::string> identity;
  std::optional<std::string> package;

  bool operator==(const FoldedProvider &) const = default;
};

FoldedProvider foldProvider(const std::vector<config::Entry> &entries, const std::string &id);

}  // namespace lazycode::schema::provider_configured
