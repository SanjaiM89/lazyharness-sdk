#pragma once

#include <string>

#include "schema/codec.hpp"

namespace lazycode::schema::config::worktree {

struct Info {
  // Parent directory for new worktrees, relative to the project's primary
  // checkout when not absolute.
  std::string directory;

  bool operator==(const Info &) const = default;
};

}  // namespace lazycode::schema::config::worktree

namespace lazycode::schema {

template <>
struct Codec<config::worktree::Info> {
  static config::worktree::Info decode(const Json &value);
  static Json encode(const config::worktree::Info &value);
};

}  // namespace lazycode::schema
