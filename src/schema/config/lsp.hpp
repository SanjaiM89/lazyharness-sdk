#pragma once

#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::config::lsp {

struct Disabled {
  bool operator==(const Disabled &) const = default;
};

struct Server {
  std::vector<std::string> command;
  std::optional<std::vector<std::string>> extensions;
  std::optional<bool> disabled;
  std::optional<std::map<std::string, std::string>> env;
  std::optional<std::map<std::string, Json>> initialization;

  bool operator==(const Server &) const = default;
};

using Entry = std::variant<Disabled, Server>;
using Info = std::variant<bool, std::map<std::string, Entry>>;

}  // namespace lazycode::schema::config::lsp

namespace lazycode::schema {

template <>
struct Codec<config::lsp::Entry> {
  static config::lsp::Entry decode(const Json &value);
  static Json encode(const config::lsp::Entry &value);
};

template <>
struct Codec<config::lsp::Info> {
  static config::lsp::Info decode(const Json &value);
  static Json encode(const config::lsp::Info &value);
};

}  // namespace lazycode::schema
