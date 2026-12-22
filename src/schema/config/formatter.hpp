#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config::formatter {

struct Entry {
  std::optional<bool> disabled;
  std::optional<std::vector<std::string>> command;
  std::optional<std::map<std::string, std::string>> environment;
  std::optional<std::vector<std::string>> extensions;

  bool operator==(const Entry &) const = default;
};

// A boolean toggles the built-in formatters; a map overrides named ones.
using Info = std::variant<bool, std::map<std::string, Entry>>;

}  // namespace lazycode::schema::config::formatter

namespace lazycode::schema {

template <>
struct Codec<config::formatter::Entry> {
  static config::formatter::Entry decode(const Json &value);
  static Json encode(const config::formatter::Entry &value);
};

template <>
struct Codec<config::formatter::Info> {
  static config::formatter::Info decode(const Json &value);
  static Json encode(const config::formatter::Info &value);
};

}  // namespace lazycode::schema
