#include "schema/config_policy_plugin.hpp"

#include <utility>

namespace lazycode::schema::config_policy_plugin {

using config::policy::Action;
using config::policy::Effect;

bool integrationDenied(const std::vector<managed_policy::Statement> &statements,
                       const std::map<std::string, std::optional<std::string>> &accounts,
                       const std::string &integrationID) {
  std::optional<std::string> account;
  const auto found = accounts.find(integrationID);
  if (found != accounts.end()) account = found->second;
  return managed_policy::decision(statements, Action::integrationUse,
                                  managed_policy::integrationResource(integrationID, account)) == Effect::deny;
}

std::vector<std::string> apply(const std::vector<managed_policy::Statement> &statements,
                               const std::map<std::string, std::optional<std::string>> &accounts,
                               const std::map<std::string, std::string> &suppliers, Editors &editors) {
  std::vector<std::string> deniedEnabled;

  if (editors.provider.list && editors.provider.remove) {
    for (const auto &record : editors.provider.list()) {
      // A provider a well-known origin defines belongs to that origin; others
      // to their own integration.
      std::string integration = record.id;
      const auto supplier = suppliers.find(record.id);
      if (supplier != suppliers.end()) {
        integration = supplier->second;
      } else if (record.integrationID) {
        integration = *record.integrationID;
      }
      const bool denied = managed_policy::decision(statements, Action::providerUse, record.id) == Effect::deny ||
                          integrationDenied(statements, accounts, integration);
      if (!denied) continue;
      editors.provider.remove(record.id);
      // Skip unconfigured catalog entries; deny-all policies would otherwise
      // report the whole catalog.
      if (record.activation == "enabled") deniedEnabled.push_back(record.id);
    }
  }

  // Every built-in web search provider shares its integration's ID.
  if (editors.websearch.list && editors.websearch.remove) {
    for (const auto &id : editors.websearch.list()) {
      if (managed_policy::decision(statements, Action::websearchUse, id) == Effect::deny ||
          integrationDenied(statements, accounts, id)) {
        editors.websearch.remove(id);
      }
    }
  }

  if (editors.mcp.list && editors.mcp.remove) {
    for (const auto &name : editors.mcp.list()) {
      if (managed_policy::decision(statements, Action::mcpUse, name) == Effect::deny) {
        editors.mcp.remove(name);
      }
    }
  }

  if (editors.skill.list && editors.skill.remove) {
    for (const auto &id : editors.skill.list()) {
      if (managed_policy::decision(statements, Action::skillUse, id) == Effect::deny) {
        editors.skill.remove(id);
      }
    }
  }

  return deniedEnabled;
}

CredentialObserver::CredentialObserver(std::map<std::string, std::optional<std::string>> accounts)
    : accounts_(std::move(accounts)) {}

bool CredentialObserver::update(const std::map<std::string, std::optional<std::string>> &next) {
  bool same = next.size() == accounts_.size();
  if (same) {
    for (const auto &[id, account] : next) {
      const auto current = accounts_.find(id);
      if (current == accounts_.end() || current->second != account) {
        same = false;
        break;
      }
    }
  }
  if (same) return false;
  accounts_ = next;
  return true;
}

}  // namespace lazycode::schema::config_policy_plugin
