#pragma once

#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::reference {

// A path is absolute; the brand carries no extra runtime check here.
using AbsolutePath = std::string;

struct LocalSource {
  AbsolutePath path;
  std::optional<std::string> description;
  std::optional<bool> hidden;

  bool operator==(const LocalSource &) const = default;
};

struct GitSource {
  std::string repository;
  std::optional<std::string> branch;
  std::optional<std::string> description;
  std::optional<bool> hidden;

  bool operator==(const GitSource &) const = default;
};

using Source = std::variant<LocalSource, GitSource>;

struct Info {
  std::string name;
  AbsolutePath path;
  std::optional<std::string> description;
  std::optional<bool> hidden;
  Source source;

  bool operator==(const Info &) const = default;
};

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::reference

namespace lazycode::schema {

template <>
struct Codec<reference::Source> {
  static reference::Source decode(const Json &value);
  static Json encode(const reference::Source &value);
};

template <>
struct Codec<reference::Info> {
  static reference::Info decode(const Json &value);
  static Json encode(const reference::Info &value);
};

}  // namespace lazycode::schema
