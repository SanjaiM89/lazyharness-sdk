#pragma once

#include <asio.hpp>

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "platform/spawner.hpp"
#include "schema/environment_files.hpp"
#include "schema/workspace.hpp"
#include "util/media.hpp"
#include "util/result.hpp"

namespace lazycode::schema::environment {

// Input for running a command whose merged output is written directly to a
// file in the target environment.
struct SpawnToFileInput {
  std::string command;
  std::vector<std::string> args;
  std::string cwd;
  std::map<std::string, std::string> env;
  std::string outputFile;
  std::optional<std::chrono::milliseconds> forceKillAfter;

  bool operator==(const SpawnToFileInput &) const = default;
};

struct SpawnedFileExit {
  // Exactly one of code and signal is set: a null code reports a signal kill.
  std::optional<int> code;
  std::optional<std::string> signal;
  std::optional<double> bytes;
  std::optional<double> lines;
  std::optional<std::string> outputError;

  bool operator==(const SpawnedFileExit &) const = default;
};

// The typed PlatformError returned by the process-backed spawnToFile helper.
struct SpawnToFileError {
  static constexpr std::string_view tag = "PlatformError";

  std::string module = "Environment";
  std::string method = "spawnToFile";
  std::string description;

  std::string message() const;

  bool operator==(const SpawnToFileError &) const = default;
};

struct SpawnedFileProcess {
  int pid = 0;
  std::function<asio::awaitable<Result<SpawnedFileExit, SpawnToFileError>>()> exit;
  // Accepts POSIX signal names such as "SIGTERM" and "SIGKILL".
  std::function<Result<void, SpawnToFileError>(const std::string &)> kill;
};

using SpawnToFileFunction =
    std::function<asio::awaitable<Result<SpawnedFileProcess, SpawnToFileError>>(SpawnToFileInput)>;

// Defaults a driver can declare for the environment it targets.
struct DriverOptions {
  std::optional<util::media::PathFlavor> path;
  std::optional<bool> caseInsensitive;
  std::optional<std::string> shell;
  std::function<Result<std::optional<std::string>, Json>()> home;
  // Absent means no rg option was declared; an engaged empty function means
  // the option was declared as undefined, which suppresses the workspace
  // default search command.
  std::optional<std::function<Result<std::string, Json>()>> rg;

  bool operator==(const DriverOptions &other) const {
    return path == other.path && caseInsensitive == other.caseInsensitive && shell == other.shell;
  }
};

struct Driver {
  std::shared_ptr<platform::Spawner> spawner;
  std::optional<Files> overrides;
  std::optional<SpawnToFileFunction> spawnToFile;
  std::optional<DriverOptions> options;
};

struct AcquiredDriver {
  Driver driver;
  // Releases the scoped backend when the operation finishes. Called once.
  std::function<void()> release;
};

using AcquireDriver = std::function<asio::awaitable<Result<AcquiredDriver, Json>>()>;

struct LazyOptions {
  std::string module;
  std::string spawnDescription;
  std::optional<DriverOptions> options;
};

// Builds a Driver that acquires a scoped backend for every file, spawn and
// spawnToFile operation, mapping acquire failures into Environment.Failed
// (files) or a PlatformError (spawn and spawnToFile).
Driver lazy(AcquireDriver acquire, LazyOptions config);

// A cause value mirroring the upstream Link.Closed tagged error.
struct LinkClosedCause {
  static constexpr std::string_view tag = "Link.Closed";

  bool operator==(const LinkClosedCause &) const = default;
};

// Classifies direct and wrapped transient link failures recursively.
bool isTransientLinkFailure(const Failed &cause);
bool isTransientLinkFailure(const workspace::ProviderError &cause);
bool isTransientLinkFailure(const LinkClosedCause &cause);
bool isTransientLinkFailure(const Json &cause);
bool isTransientLinkFailure(std::nullptr_t);

}  // namespace lazycode::schema::environment
