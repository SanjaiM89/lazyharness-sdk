#pragma once

#include <asio.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "schema/environment_driver.hpp"
#include "util/media.hpp"

namespace lazycode::schema::environment {

inline constexpr std::size_t EXEC_MAX_DATA_BYTES = 64u * 1024u * 1024u;
inline constexpr std::size_t EXEC_MAX_ERROR_BYTES = 64u * 1024u;

// Process-backed Files implementation over GNU stat/find/coreutils. One
// process runs per operation and "$1" is always the target path. Scripts use
// the exit-code protocol 44/45/46 so classifications do not parse localized
// error text, with LC_ALL=C pinning the one stderr match that remains.
Files execDefaults(std::shared_ptr<platform::Spawner> spawner);

using SpawnToFileFunction =
    std::function<asio::awaitable<Result<SpawnedFileProcess, SpawnToFileError>>(SpawnToFileInput)>;

// The target's own sh writes merged output straight to the output file. The
// target path rules decide whether the process starts detached.
SpawnToFileFunction execSpawnToFile(std::shared_ptr<platform::Spawner> spawner, util::media::PathFlavor paths);

// True when every required file operation has a callback.
bool isCompleteFiles(const Files &files);

// Returns overrides unchanged when they cover every required operation;
// otherwise fills missing operations from execDefaults and keeps overrides.
Files makeFiles(const Driver &driver);
Files makeFiles(std::shared_ptr<platform::Spawner> spawner, std::optional<Files> overrides = std::nullopt);

}  // namespace lazycode::schema::environment
