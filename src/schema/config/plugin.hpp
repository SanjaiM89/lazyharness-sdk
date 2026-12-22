#pragma once

#include <map>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config::plugin {

struct Entry {
  std::string package;
  std::optional<std::map<std::string, Json>> options;

  bool operator==(const Entry &) const = default;
};

using Plugin = std::variant<std::string, Entry>;
using Plugins = std::vector<Plugin>;

}  // namespace lazycode::schema::config::plugin

namespace lazycode::schema {

template <>
struct Codec<config::plugin::Plugin> {
  static config::plugin::Plugin decode(const Json &value);
  static Json encode(const config::plugin::Plugin &value);
};

}  // namespace lazycode::schema
