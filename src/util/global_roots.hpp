#pragma once

#include <optional>
#include <string>

namespace lazycode::util {

// The environment facts the XDG roots read. Passed explicitly so tests (and
// embedders) do not need to mutate the process environment.
struct GlobalEnv {
  std::optional<std::string> dataHome;    // XDG_DATA_HOME
  std::optional<std::string> cacheHome;   // XDG_CACHE_HOME
  std::optional<std::string> configHome;  // XDG_CONFIG_HOME
  std::optional<std::string> stateHome;   // XDG_STATE_HOME
  std::string home;                      // os.homedir(): HOME on POSIX
  std::string tmpdir;                    // os.tmpdir(): TMPDIR on POSIX
};

GlobalEnv processEnv();

struct GlobalRoots {
  std::string data;
  std::string cache;
  std::string config;
  std::string state;
  std::string tmp;

  bool operator==(const GlobalRoots &) const = default;
};

// The XDG base directories that root an app's global paths, with the app name
// appended.
GlobalRoots roots(const std::string &app, const GlobalEnv &env = processEnv());

}  // namespace lazycode::util
