#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/agent.hpp"
#include "schema/codec.hpp"
#include "schema/permission.hpp"
#include "schema/session_id.hpp"

namespace lazycode::schema::plugin_permission {

// packages/plugin/src/permission.ts AssertInput: Permission.Request fields
// without the request id/message, plus an optional agent id.
struct AssertInput {
  session_id::SessionID sessionID;
  std::optional<agent::ID> agent;
  std::string action;
  std::vector<std::string> resources;
  std::optional<std::vector<std::string>> save;
  std::optional<std::map<std::string, Json>> metadata;
  std::optional<permission::Source> source;

  bool operator==(const AssertInput &) const = default;
};

}  // namespace lazycode::schema::plugin_permission

namespace lazycode::schema {

template <>
struct Codec<plugin_permission::AssertInput> {
  static plugin_permission::AssertInput decode(const Json &value);
  static Json encode(const plugin_permission::AssertInput &value);
};

}  // namespace lazycode::schema
