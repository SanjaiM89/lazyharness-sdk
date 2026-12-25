#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/permission.hpp"

namespace lazycode::schema::config_permission_v1 {

using OrderedJson = nlohmann::ordered_json;

// "ask", "allow" or "deny".
using Action = lazycode::schema::permission::Effect;

// Entries decoded straight from the source object so last-match-wins order is
// preserved.
using Entries = std::vector<std::pair<std::string, Action>>;

// A rule is either a shorthand action for every resource or an ordered map of
// resource patterns to actions.
using Rule = std::variant<Action, Entries>;

using Info = std::vector<std::pair<std::string, Rule>>;

bool isActionOnlyKey(std::string_view key);

Info decode(const OrderedJson &value);
Info decode(const Json &value);

Rule decodeRule(const OrderedJson &value);
Entries decodeEntries(const OrderedJson &value);

Json encode(const Info &value);
OrderedJson encodeOrdered(const Info &value);
Json encodeRule(const Rule &value);

}  // namespace lazycode::schema::config_permission_v1

namespace lazycode::schema {

template <>
struct Codec<config_permission_v1::Entries> {
  static config_permission_v1::Entries decode(const Json &value);
  static Json encode(const config_permission_v1::Entries &value);
};

template <>
struct Codec<config_permission_v1::Rule> {
  static config_permission_v1::Rule decode(const Json &value);
  static Json encode(const config_permission_v1::Rule &value);
};

template <>
struct Codec<config_permission_v1::Info> {
  static config_permission_v1::Info decode(const Json &value);
  static Json encode(const config_permission_v1::Info &value);
};

}  // namespace lazycode::schema
