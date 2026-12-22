#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "schema/codec.hpp"

namespace lazycode::schema::config::policy {

enum class Effect { allow, deny };
std::string_view toString(Effect value);

enum class Action {
  providerUse,
  toolUse,
  experimentalToolAuto,
  experimentalPermissionSave,
  experimentalServerPair,
  integrationConnect,
  integrationUse,
  mcpUse,
  skillUse,
  pluginUse,
  websearchUse,
};
std::string_view toString(Action value);
std::optional<Action> actionFromString(std::string_view value);

struct Statement {
  Action action = Action::providerUse;
  std::string resource;
  Effect effect = Effect::allow;

  bool operator==(const Statement &) const = default;
};

using Info = Statement;

// Before mcp.use, skill.use and plugin.use existed, integration.use covered
// them with a resource prefix. Only prefixed resources convert.
Statement normalize(const Statement &policy);

}  // namespace lazycode::schema::config::policy

namespace lazycode::schema {

template <>
struct Codec<config::policy::Effect> {
  static config::policy::Effect decode(const Json &value);
  static Json encode(config::policy::Effect value);
};

template <>
struct Codec<config::policy::Action> {
  static config::policy::Action decode(const Json &value);
  static Json encode(config::policy::Action value);
};

template <>
struct Codec<config::policy::Statement> {
  static config::policy::Statement decode(const Json &value);
  static Json encode(const config::policy::Statement &value);
};

}  // namespace lazycode::schema
