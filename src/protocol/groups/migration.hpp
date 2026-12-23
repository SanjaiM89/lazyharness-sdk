#pragma once

#include <optional>
#include <string>
#include <variant>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

struct V1MigrationProgress {
  std::string label;
  std::optional<int> numerator;
  std::optional<int> denominator;

  bool operator==(const V1MigrationProgress &) const = default;
};

struct V1MigrationRequired {
  bool operator==(const V1MigrationRequired &) const = default;
};
struct V1MigrationCompleted {
  bool operator==(const V1MigrationCompleted &) const = default;
};
struct V1MigrationRunning {
  V1MigrationProgress progress;

  bool operator==(const V1MigrationRunning &) const = default;
};
struct V1MigrationFailed {
  std::string error;

  bool operator==(const V1MigrationFailed &) const = default;
};

// The V1 -> V2 session history migration's state, tagged by `status`.
using V1MigrationStatus =
    std::variant<V1MigrationRequired, V1MigrationCompleted, V1MigrationRunning, V1MigrationFailed>;

// server.migration: the V1 migration status route.
Group makeMigrationGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::V1MigrationProgress> {
  static lazycode::protocol::groups::V1MigrationProgress decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::V1MigrationProgress &value);
};

template <>
struct Codec<lazycode::protocol::groups::V1MigrationStatus> {
  static lazycode::protocol::groups::V1MigrationStatus decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::V1MigrationStatus &value);
};

}  // namespace lazycode::schema
