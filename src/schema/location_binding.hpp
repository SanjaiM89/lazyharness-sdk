#pragma once

#include <functional>
#include <optional>
#include <string>

#include "schema/location.hpp"
#include "schema/project.hpp"

namespace lazycode::schema::location_binding {

// The subset of Project.Resolved this layer copies into a Location.
struct Resolved {
  std::string id;
  std::string directory;
  std::string canonical;
  std::optional<project::Vcs> vcs;

  bool operator==(const Resolved &) const = default;
};

// Injected dependencies of the upstream Location layer.
struct Services {
  // Whether the location runs on this host (EnvironmentHost.available).
  bool hostAvailable = false;
  // FSUtil.isDir; only consulted for a local workspace-less location.
  std::function<bool(const std::string &directory)> isDir;
  // Project.resolve(directory, { persist, local }).
  std::function<Resolved(const std::string &directory, bool persist, bool local)> resolve;
};

struct Interface {
  std::string directory;
  std::optional<std::string> workspaceID;
  location::ProjectRef project;
  std::optional<project::Vcs> vcs;

  bool operator==(const Interface &) const = default;
};

// Binds a Location.Ref to its resolved project and VCS information. A local
// workspace-less path only persists when it is an existing directory, avoiding
// creating or unarchiving a Project row for a path the filesystem layer is
// about to reject. A remote or workspace location persists without probing.
Interface bind(const location::Ref &ref, const Services &services);

}  // namespace lazycode::schema::location_binding
