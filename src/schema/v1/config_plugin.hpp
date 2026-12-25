#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config_plugin_v1 {

using Options = std::map<std::string, Json>;

using Entry = std::pair<std::string, Options>;
using Spec = std::variant<std::string, Entry>;

}  // namespace lazycode::schema::config_plugin_v1

namespace lazycode::schema {

template <>
struct Codec<config_plugin_v1::Spec> {
  static config_plugin_v1::Spec decode(const Json &value);
  static Json encode(const config_plugin_v1::Spec &value);
};

}  // namespace lazycode::schema
