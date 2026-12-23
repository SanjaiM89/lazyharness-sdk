#pragma once

#include <optional>
#include <string>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// A worktree operation that failed in a way the client can act on.
struct WorktreeError {
  struct Data {
    std::string message;
    std::optional<bool> forceRequired;

    bool operator==(const Data &) const = default;
  };

  Data data;

  bool operator==(const WorktreeError &) const = default;
};

// server.worktree: project-based worktree management routes.
Group makeWorktreeGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::WorktreeError> {
  static lazycode::protocol::groups::WorktreeError decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::WorktreeError &value);
};

}  // namespace lazycode::schema
