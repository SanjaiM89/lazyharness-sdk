#pragma once

#include <asio.hpp>

#include <functional>
#include <memory>
#include <string>

#include "platform/spawner.hpp"
#include "schema/environment.hpp"
#include "schema/environment_files.hpp"

namespace lazycode::schema::environment {

// The host filesystem binding over raw POSIX calls. Stat and list keep lstat
// semantics for symlinks while content operations follow symlinks.
const Files &localFiles();

struct LocalDriver {
  std::shared_ptr<platform::Spawner> spawner;
  Files overrides;
};

LocalDriver makeLocalDriver(std::shared_ptr<platform::Spawner> spawner = nullptr);

// Closes a staged replacement handle, ignoring close failures, then removes the
// temporary file unless it was already moved into place.
asio::awaitable<void> closeStagedFile(std::function<void()> close, const std::string &temporary, bool moved);

}  // namespace lazycode::schema::environment
