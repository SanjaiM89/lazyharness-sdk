#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "schema/environment.hpp"
#include "schema/environment_driver.hpp"
#include "schema/environment_files.hpp"
#include "platform/spawner.hpp"
#include "util/media.hpp"
#include "util/result.hpp"

namespace lazycode::schema::environment {

struct Options {
  std::optional<bool> local;
  std::optional<bool> available;
  std::optional<util::media::PathFlavor> path;
  std::optional<bool> caseInsensitive;
  std::optional<std::string> shell;
  std::function<Result<std::optional<std::string>, Json>()> home;
  // Absent leaves rg up to the driver/default; an engaged empty function sets
  // rg to undefined.
  std::optional<std::function<Result<std::string, Json>()>> rg;
};

struct Interface {
  ID id;
  bool local = false;
  bool available = true;
  util::media::PathFlavor path{false};
  std::optional<bool> caseInsensitive;
  std::optional<std::string> shell;
  std::function<Result<std::optional<std::string>, Json>()> home;
  std::function<Result<std::string, Json>()> rg;
  Files files;
  std::shared_ptr<platform::Spawner> spawner;
  SpawnToFileFunction spawnToFile;
};

Interface make(ID id, Driver driver, Options options = {});

// Bare server Location handle for hosts without a local execution plane.
Interface bare(std::shared_ptr<platform::Spawner> spawner = nullptr);

// The computer the server runs on.
Interface local(std::shared_ptr<platform::Spawner> spawner);

// A workspace sandbox environment with POSIX path rules and sh.
Interface workspace(const std::string &id, Driver driver);

// A total environment handle whose every operation fails loudly with message.
Interface unavailable(ID id, const std::string &message);

// Like unavailable, but the Environment.Failed cause is the supplied typed
// error JSON rather than a plain Error carrying message.
Interface unavailable(ID id, const Json &cause, const std::string &message);

}  // namespace lazycode::schema::environment
