#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>

#include "schema/codec.hpp"

namespace lazycode::schema::config::reference {

struct Git {
  std::string repository;
  std::optional<std::string> branch;
  std::optional<std::string> description;
  std::optional<bool> hidden;

  bool operator==(const Git &) const = default;
};

struct Local {
  std::string path;
  std::optional<std::string> description;
  std::optional<bool> hidden;

  bool operator==(const Local &) const = default;
};

using Entry = std::variant<std::string, Git, Local>;
using Info = std::map<std::string, Entry>;

}  // namespace lazycode::schema::config::reference

namespace lazycode::schema {

template <>
struct Codec<config::reference::Entry> {
  static config::reference::Entry decode(const Json &value);
  static Json encode(const config::reference::Entry &value);
};

}  // namespace lazycode::schema
