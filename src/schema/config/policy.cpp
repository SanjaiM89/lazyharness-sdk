#include "schema/config/policy.hpp"

#include <map>

namespace lazycode::schema::config::policy {

std::string_view toString(Effect value) { return value == Effect::allow ? "allow" : "deny"; }

std::string_view toString(Action value) {
  switch (value) {
    case Action::providerUse: return "provider.use";
    case Action::toolUse: return "tool.use";
    case Action::experimentalToolAuto: return "experimental.tool.auto";
    case Action::experimentalPermissionSave: return "experimental.permission.save";
    case Action::experimentalServerPair: return "experimental.server.pair";
    case Action::integrationConnect: return "integration.connect";
    case Action::integrationUse: return "integration.use";
    case Action::mcpUse: return "mcp.use";
    case Action::skillUse: return "skill.use";
    case Action::pluginUse: return "plugin.use";
    case Action::websearchUse: return "websearch.use";
  }
  return "provider.use";
}

std::optional<Action> actionFromString(std::string_view value) {
  if (value == "provider.use") return Action::providerUse;
  if (value == "tool.use") return Action::toolUse;
  if (value == "experimental.tool.auto") return Action::experimentalToolAuto;
  if (value == "experimental.permission.save") return Action::experimentalPermissionSave;
  if (value == "experimental.server.pair") return Action::experimentalServerPair;
  if (value == "integration.connect") return Action::integrationConnect;
  if (value == "integration.use") return Action::integrationUse;
  if (value == "mcp.use") return Action::mcpUse;
  if (value == "skill.use") return Action::skillUse;
  if (value == "plugin.use") return Action::pluginUse;
  if (value == "websearch.use") return Action::websearchUse;
  return std::nullopt;
}

namespace {

std::optional<Action> legacy(const std::string &prefix) {
  if (prefix == "mcp") return Action::mcpUse;
  if (prefix == "skill") return Action::skillUse;
  if (prefix == "plugin") return Action::pluginUse;
  return std::nullopt;
}

}  // namespace

Statement normalize(const Statement &policy) {
  if (policy.action != Action::integrationUse) return policy;
  const size_t separator = policy.resource.find(':');
  if (separator == std::string::npos) return policy;
  const auto action = legacy(policy.resource.substr(0, separator));
  if (!action) return policy;
  return Statement{.action = *action, .resource = policy.resource.substr(separator + 1), .effect = policy.effect};
}

}  // namespace lazycode::schema::config::policy

namespace lazycode::schema {
namespace cfg_policy = config::policy;

cfg_policy::Effect Codec<cfg_policy::Effect>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  if (text == "allow") return cfg_policy::Effect::allow;
  if (text == "deny") return cfg_policy::Effect::deny;
  detail::mismatch("a policy effect", value);
}

Json Codec<cfg_policy::Effect>::encode(cfg_policy::Effect value) { return std::string(cfg_policy::toString(value)); }

cfg_policy::Action Codec<cfg_policy::Action>::decode(const Json &value) {
  const std::string text = Codec<std::string>::decode(value);
  const auto parsed = cfg_policy::actionFromString(text);
  if (!parsed) detail::mismatch("a policy action", value);
  return *parsed;
}

Json Codec<cfg_policy::Action>::encode(cfg_policy::Action value) { return std::string(cfg_policy::toString(value)); }

cfg_policy::Statement Codec<cfg_policy::Statement>::decode(const Json &value) {
  ObjectDecoder fields(value);
  cfg_policy::Statement out;
  out.action = fields.required<cfg_policy::Action>("action");
  out.resource = fields.required<std::string>("resource");
  out.effect = fields.required<cfg_policy::Effect>("effect");
  return cfg_policy::normalize(out);
}

Json Codec<cfg_policy::Statement>::encode(const cfg_policy::Statement &value) {
  Json out = Json::object();
  out["action"] = cfg_policy::toString(value.action);
  out["resource"] = value.resource;
  out["effect"] = cfg_policy::toString(value.effect);
  return out;
}

}  // namespace lazycode::schema
