#pragma once

#include <optional>
#include <string>
#include <variant>

#include "protocol/api.hpp"
#include "schema/reference.hpp"

namespace lazycode::protocol::groups {

// Reference source with the internal description and hidden fields omitted.
struct PublicLocalSource {
  lazycode::schema::reference::AbsolutePath path;

  bool operator==(const PublicLocalSource &) const = default;
};
struct PublicGitSource {
  std::string repository;
  std::optional<std::string> branch;

  bool operator==(const PublicGitSource &) const = default;
};
// Tagged by `type`: local or git.
using PublicSource = std::variant<PublicLocalSource, PublicGitSource>;

struct PublicInfo {
  std::string name;
  lazycode::schema::reference::AbsolutePath path;
  std::optional<std::string> description;
  std::optional<bool> hidden;
  PublicSource source;

  bool operator==(const PublicInfo &) const = default;
};

// server.reference: location-scoped project references.
Group makeReferenceGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::PublicSource> {
  static lazycode::protocol::groups::PublicSource decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::PublicSource &value);
};

template <>
struct Codec<lazycode::protocol::groups::PublicInfo> {
  static lazycode::protocol::groups::PublicInfo decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::PublicInfo &value);
};

}  // namespace lazycode::schema
