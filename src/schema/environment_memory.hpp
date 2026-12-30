#pragma once

#include <asio.hpp>

#include <functional>
#include <memory>
#include <string>
#include <string_view>

#include "schema/environment.hpp"
#include "schema/environment_files.hpp"

namespace lazycode::schema::environment {

namespace detail {
struct MemoryState;
}

// The command shape reported by the memory spawner failure. A non-standard
// command is described as a pipeline, matching the upstream driver.
struct MemoryCommand {
  bool standardCommand = true;
  std::string command;

  bool operator==(const MemoryCommand &) const = default;
};

// The typed PlatformError returned whenever a process is spawned in a memory
// environment.
struct MemorySpawnError {
  static constexpr std::string_view tag = "PlatformError";

  std::string module = "EnvironmentMemory";
  std::string method = "spawn";
  std::string pathOrDescriptor;
  Failed cause;

  std::string message() const;

  bool operator==(const MemorySpawnError &) const = default;
};

// An in-memory filesystem implementing the complete Files override set. File
// and directory operations are deferred until their awaitable is awaited, so
// callers observe state at execution time like upstream Effect values.
class MemoryDriver {
 public:
  MemoryDriver();
  explicit MemoryDriver(std::function<double()> clock);

  // Complete overrides exposed as Files callbacks. Optional capabilities stay
  // empty because the memory backend has no native stream or realpath.
  Files files() const;

  // Records a symlink whose stored target is returned by stat and list.
  asio::awaitable<Result<void, FileError>> symlink(const std::string &target, const std::string &path) const;

  // The memory driver cannot spawn processes; every command reports a typed
  // PlatformError carrying a Failed cause.
  MemorySpawnError spawn(const MemoryCommand &command) const;

 private:
  std::shared_ptr<detail::MemoryState> state_;
};

}  // namespace lazycode::schema::environment
