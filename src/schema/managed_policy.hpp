#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"
#include "schema/config.hpp"
#include "schema/config/policy.hpp"
#include "schema/credential.hpp"
#include "schema/permission_policy.hpp"
#include "util/wildcard.hpp"

namespace lazycode::schema::managed_policy {

// A policy statement from a config document, with the message a denial shows.
// Mirrors the upstream object spread `{ ...policy, message }`.
struct Statement {
  config::policy::Action action = config::policy::Action::providerUse;
  std::string resource;
  config::policy::Effect effect = config::policy::Effect::allow;
  std::string message;

  bool operator==(const Statement &) const = default;
};

// Adapter for an upstream config Entry document. The port has no separate
// integration document type yet, so callers mark organization-owned documents
// explicitly (`integration`) and pass the organization behind the connection.
struct Document {
  config::Document document;
  bool integration = false;
  std::optional<std::string> organization;

  bool operator==(const Document &) const = default;
};

// Every policy statement in config, earliest-loaded first so it wins, each
// with the message a denial shows.
std::vector<Statement> statements(const std::vector<Document> &entries);
std::vector<Statement> statements(const std::vector<config::Entry> &entries);

// The statement deciding `action` on `resource`: the last match, since
// statements are earliest-loaded last.
template <class Policy>
const Policy *match(const std::vector<Policy> &policies, config::policy::Action action, const std::string &resource,
                    std::optional<bool> ignoreCase = std::nullopt) {
  for (auto it = policies.rbegin(); it != policies.rend(); ++it) {
    if (it->action == action && util::wildcard::match(resource, it->resource, ignoreCase)) return &*it;
  }
  return nullptr;
}

template <class Policy>
config::policy::Effect decision(const std::vector<Policy> &policies, config::policy::Action action,
                                const std::string &resource) {
  const Policy *found = match(policies, action, resource);
  return found ? found->effect : config::policy::Effect::allow;
}

struct ToolRequest {
  std::string action;
  std::vector<std::string> resources;
  std::optional<std::vector<std::string>> save;
  std::optional<std::map<std::string, Json>> metadata;
};

struct ToolDecision {
  // Config policies only allow or deny; an auto-save denial raises an `ask`.
  permission::Effect effect = permission::Effect::ask;
  std::optional<std::string> message;

  bool operator==(const ToolDecision &) const = default;
};

inline std::optional<std::string> messageOf(const Statement &statement) { return statement.message; }

template <class Policy>
std::optional<std::string> messageOf(const Policy &) {
  return std::nullopt;
}

template <class Policy>
bool opaqueShellDenied(const std::vector<Policy> &policies, config::policy::Action action) {
  for (auto it = policies.rbegin(); it != policies.rend(); ++it) {
    const Policy &policy = *it;
    if (policy.action != action) continue;
    const bool matched =
        policy.effect == config::policy::Effect::allow
            ? policy.resource == "*" || policy.resource == "shell:*"
            : policy.resource == "*" || policy.resource.starts_with("shell:");
    if (!matched) continue;
    return policy.effect == config::policy::Effect::deny;
  }
  return false;
}

// Deciding tool policy for a permission request (`tool.use` deny outranks
// `experimental.tool.auto` deny).
template <class Policy>
std::optional<ToolDecision> toolPolicy(const std::vector<Policy> &policies, const ToolRequest &request,
                                       const permission_policy::EvaluateOptions &options = {}) {
  for (const auto &resource : request.resources) {
    const Policy *denied =
        match(policies, config::policy::Action::toolUse, request.action + ":" + resource,
              permission_policy::ignoresCase(request.action, resource, options));
    if (denied && denied->effect == config::policy::Effect::deny) {
      return ToolDecision{.effect = permission::Effect::deny, .message = messageOf(*denied)};
    }
  }
  for (const auto &resource : request.resources) {
    const Policy *autoDenied =
        match(policies, config::policy::Action::experimentalToolAuto, request.action + ":" + resource,
              permission_policy::ignoresCase(request.action, resource, options));
    if (autoDenied && autoDenied->effect == config::policy::Effect::deny) {
      return ToolDecision{.effect = permission::Effect::ask, .message = std::nullopt};
    }
  }
  // A shell command the scanner could not analyze requires approval unless a
  // later broad allow lifts earlier shell denies.
  if (request.action == "shell" && request.metadata) {
    const auto reason = request.metadata->find("reason");
    if (reason != request.metadata->end() && reason->second.is_string()) {
      if (opaqueShellDenied(policies, config::policy::Action::toolUse) ||
          opaqueShellDenied(policies, config::policy::Action::experimentalToolAuto)) {
        return ToolDecision{.effect = permission::Effect::ask, .message = std::nullopt};
      }
    }
  }
  return std::nullopt;
}

// True when `experimental.permission.save` denies saving or replaying approvals
// for the request.
template <class Policy>
bool saveDenied(const std::vector<Policy> &policies, const ToolRequest &request,
                const permission_policy::EvaluateOptions &options = {}) {
  std::vector<std::string> resources = request.resources;
  if (request.save) resources.insert(resources.end(), request.save->begin(), request.save->end());
  for (const auto &resource : resources) {
    const Policy *found =
        match(policies, config::policy::Action::experimentalPermissionSave,
              request.action + ":" + resource, permission_policy::ignoresCase(request.action, resource, options));
    if (found && found->effect == config::policy::Effect::deny) return true;
  }
  return false;
}

// The `integration.use` resource for what an integration supplies:
// `<integration>#<account>` when a connection with a known account backs it,
// otherwise the bare integration ID (env keys, local config, the signed-out
// free tier).
std::string integrationResource(const std::string &integrationID,
                                const std::optional<std::string> &account = std::nullopt);

// The organization, or failing that the account, a stored credential belongs
// to.
std::optional<std::string> account(const credential::Value &value);

// The account behind each integration's active stored credential.
std::map<std::string, std::optional<std::string>> accounts(const std::vector<credential::Entry> &credentials);

}  // namespace lazycode::schema::managed_policy
