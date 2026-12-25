#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "schema/codec.hpp"
#include "schema/event.hpp"

namespace lazycode::schema::permission_policy {
struct Policy;
}

namespace lazycode::schema::skill {

using ID = std::string;
using Name = std::string;
using AbsolutePath = std::string;

struct DirectorySource {
  AbsolutePath path;

  bool operator==(const DirectorySource &) const = default;
};

struct UrlSource {
  std::string url;

  bool operator==(const UrlSource &) const = default;
};

struct Info {
  ID id;
  Name name;
  std::optional<std::string> description;
  std::optional<bool> autoinvoke;
  AbsolutePath path;
  // The SKILL.md body. Empty for a skill whose body loads on demand, such as
  // an MCP skill.
  std::string content;

  bool operator==(const Info &) const = default;
};

struct EmbeddedSource {
  Info skill;

  bool operator==(const EmbeddedSource &) const = default;
};

using Source = std::variant<DirectorySource, UrlSource, EmbeddedSource>;

// Skills the policy does not deny, in source order.
std::vector<Info> available(const std::vector<Info> &skills,
                            const permission_policy::Policy &policy);

// Sources compare by their location, not by every carried field.
bool equals(const Source &a, const Source &b);
// A stable identity for a source, such as "directory:/path".
std::string key(const Source &source);

namespace events {

const event::Definition &Updated();
const std::vector<event::Definition> &Definitions();

}  // namespace events

}  // namespace lazycode::schema::skill

namespace lazycode::schema {

template <>
struct Codec<skill::Info> {
  static skill::Info decode(const Json &value);
  static Json encode(const skill::Info &value);
};

template <>
struct Codec<skill::Source> {
  static skill::Source decode(const Json &value);
  static Json encode(const skill::Source &value);
};

}  // namespace lazycode::schema
