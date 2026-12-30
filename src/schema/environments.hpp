#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "platform/spawner.hpp"
#include "schema/environment.hpp"
#include "schema/environment_driver.hpp"
#include "schema/environment_index.hpp"
#include "schema/environment_path.hpp"
#include "schema/workspace.hpp"

namespace lazycode::schema::environments {

// Injections standing in for the EnvironmentHost, Workspace and Machines
// services. Callbacks describe the current service state; none wakes a cold
// workspace or provisions a backing resource.
struct Source {
  bool hostAvailable = true;
  std::shared_ptr<platform::Spawner> spawner;
  // Returns the lazy per-operation driver for a workspace ID.
  std::function<environment::Driver(const std::string &)> connectWorkspace;
  // Whether the logical workspace row exists.
  std::function<bool(const std::string &)> workspaceExists;
  // Whether the workspace currently holds a live in-memory connection.
  std::function<bool(const std::string &)> workspaceConnected;
  // The machine environment; fails only with Machines.NotFound.
  std::function<Result<environment::Interface, environment_path::NotFound>(const std::string &)> machineGet;
  // Succeeds when the machine's worker is connected. Errors are encoded
  // Machine.NotSent / Machines.NotFound values used only for the availability
  // message.
  std::function<Result<void, Json>(const std::string &)> machineReady;
};

using LookupError = std::variant<workspace::NotFound, environment_path::NotFound>;

// The host environment: local when the host has a local execution plane,
// otherwise the bare unavailable handle.
environment::Interface local(const Source &source);

// A workspace sandbox environment over the lazy workspace driver.
environment::Interface sandbox(const Source &source, const std::string &workspaceID);

// Total lookup: local, a workspace sandbox, or a machine. A removed machine
// yields a failing Environment.Unavailable handle instead of falling back to
// the host.
environment::Interface get(const Source &source, const std::string &id);

// Strict lookup: fails immediately with Workspace.NotFound or
// Machines.NotFound without provisioning a workspace or waking a sandbox.
Result<environment::Interface, LookupError> lookup(const Source &source, const std::string &id);

// Whether the environment prefix is local, a registered workspace, or a
// registered paired machine.
bool has(const Source &source, const std::string &id);

// Ready, Cold for an existing disconnected workspace, or Unavailable with the
// error message. Never wakes a cold sandbox.
environment::Availability availability(const Source &source, const std::string &id);

}  // namespace lazycode::schema::environments
