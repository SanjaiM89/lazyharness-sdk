#pragma once

#include <optional>
#include <string>

#include "util/global_roots.hpp"

namespace lazycode::util {

// Process-wide paths. `home` honours OPENCODE_TEST_HOME like upstream.
struct GlobalPaths {
  std::string home;
  std::string data;
  std::string bin;
  std::string log;
  std::string repos;
  std::string cache;
  std::string config;
  std::string state;
  std::string tmp;
};

// Pure: computes the paths without touching the filesystem.
GlobalPaths globalPaths(const GlobalEnv &env = processEnv());

// The acquired service: same fields, with overrides applied.
struct GlobalService {
  std::string home;
  std::string data;
  std::string cache;
  std::string config;
  std::string state;
  std::string tmp;
  std::string bin;
  std::string log;
  std::string repos;
};

struct GlobalOverrides {
  std::optional<std::string> home;
  std::optional<std::string> data;
  std::optional<std::string> cache;
  std::optional<std::string> config;
  std::optional<std::string> state;
  std::optional<std::string> tmp;
  std::optional<std::string> bin;
  std::optional<std::string> log;
  std::optional<std::string> repos;
};

GlobalService makeGlobal(const GlobalPaths &paths, const GlobalOverrides &overrides = {});

// Creates every service directory and canonicalizes the default tmp, like
// building the upstream layer.
GlobalService acquireGlobal(const GlobalPaths &paths, const GlobalOverrides &overrides = {});

}  // namespace lazycode::util
