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

struct Driver {
  std::shared_ptr<platform::Spawner> spawner;
  std::optional<Files> overrides;
};

}  // namespace lazycode::schema::environment
