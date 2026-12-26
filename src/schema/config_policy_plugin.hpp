#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config.hpp"
#include "schema/managed_policy.hpp"

namespace lazycode::schema::config_policy_plugin {

inline constexpr std::string_view PLUGIN_ID = "opencode.config.policy";

// One entry of the provider catalog as seen by the plugin's transform.
struct ProviderRecord {
  std::string id;
  std::optional<std::string> integrationID;
  // "enabled" for an explicitly active provider in the upstream catalog.
  std::optional<std::string> activation;
};

struct ProviderEditor {
  std::function<std::vector<ProviderRecord>()> list;
  std::function<void(const std::string &id)> remove;
};

struct WebSearchEditor {
  std::function<std::vector<std::string>()> list;
  std::function<void(const std::string &id)> remove;
};

struct McpEditor {
  std::function<std::vector<std::string>()> list;
  std::function<void(const std::string &name)> remove;
};

struct SkillEditor {
  std::function<std::vector<std::string>()> list;
  std::function<void(const std::string &id)> remove;
};

struct Editors {
  ProviderEditor provider;
  WebSearchEditor websearch;
  McpEditor mcp;
  SkillEditor skill;
};

// Whether `integration.use` denies the integration for its active account.
// `accounts` maps each integration to the account behind its active stored
// credential; a missing entry means no account.
bool integrationDenied(const std::vector<managed_policy::Statement> &statements,
                       const std::map<std::string, std::optional<std::string>> &accounts,
                       const std::string &integrationID);

// Runs the policy plugin's four transforms over the loaded policies and active
// credential accounts. `suppliers` maps each provider defined by a well-known
// origin document to that origin's integration ID; a provider without one
// falls back to its own integration ID, then its provider ID.
//
// Providers denied by `provider.use` or by `integration.use` are removed, as
// are web search providers denied by `websearch.use` or `integration.use` (all
// built-in web search providers share their own integration ID), MCP servers
// denied by `mcp.use`, and skills denied by `skill.use`. Returns the IDs of
// active (`activation == "enabled"`) providers removed, in list order, for the
// caller's debug log; unconfigured catalog entries are not reported.
std::vector<std::string> apply(const std::vector<managed_policy::Statement> &statements,
                               const std::map<std::string, std::optional<std::string>> &accounts,
                               const std::map<std::string, std::string> &suppliers, Editors &editors);

// Tracks the account map reported by `managed_policy::accounts(credentials)`.
// Upstream reloads providers and web search only when that map changes on a
// credential update or switch.
class CredentialObserver {
 public:
  explicit CredentialObserver(std::map<std::string, std::optional<std::string>> accounts);

  // Records `next` and returns whether it differs from the previous accounts.
  bool update(const std::map<std::string, std::optional<std::string>> &next);

  const std::map<std::string, std::optional<std::string>> &accounts() const { return accounts_; }

 private:
  std::map<std::string, std::optional<std::string>> accounts_;
};

}  // namespace lazycode::schema::config_policy_plugin
