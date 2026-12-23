#pragma once

#include <string>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// A VCS provider that exists but cannot initialize a repository.
struct VcsInitNotSupportedError {
  std::string providerID;
  std::string message;

  bool operator==(const VcsInitNotSupportedError &) const = default;
};

// server.vcs: location-scoped version control routes.
Group makeVcsGroup();

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

template <>
struct Codec<lazycode::protocol::groups::VcsInitNotSupportedError> {
  static lazycode::protocol::groups::VcsInitNotSupportedError decode(const Json &value);
  static Json encode(const lazycode::protocol::groups::VcsInitNotSupportedError &value);
};

}  // namespace lazycode::schema
