#include "util/global.hpp"

#include <cstdlib>
#include <filesystem>
#include <stdexcept>

namespace lazycode::util {

GlobalPaths globalPaths(const GlobalEnv &env) {
  const GlobalRoots base = roots("opencode", env);
  const char *testHome = std::getenv("OPENCODE_TEST_HOME");
  GlobalPaths paths;
  paths.home = testHome ? testHome : env.home;
  paths.data = base.data;
  paths.bin = base.cache + "/bin";
  paths.log = base.data + "/log";
  paths.repos = base.data + "/repos";
  paths.cache = base.cache;
  paths.config = base.config;
  paths.state = base.state;
  paths.tmp = base.tmp;
  return paths;
}

GlobalService makeGlobal(const GlobalPaths &paths, const GlobalOverrides &overrides) {
  GlobalService service;
  service.home = overrides.home.value_or(paths.home);
  service.data = overrides.data.value_or(paths.data);
  service.cache = overrides.cache.value_or(paths.cache);
  service.config = overrides.config.value_or(paths.config);
  service.state = overrides.state.value_or(paths.state);
  service.tmp = overrides.tmp.value_or(paths.tmp);
  service.bin = overrides.bin.value_or(paths.bin);
  service.log = overrides.log.value_or(paths.log);
  service.repos = overrides.repos.value_or(paths.repos);
  return service;
}

GlobalService acquireGlobal(const GlobalPaths &paths, const GlobalOverrides &overrides) {
  GlobalService service = makeGlobal(paths, overrides);
  std::error_code error;
  for (const std::string &directory :
       {service.data, service.config, service.state, service.log, service.bin, service.repos, service.tmp}) {
    std::filesystem::create_directories(directory, error);
    if (error) throw std::runtime_error("cannot create directory " + directory + ": " + error.message());
  }
  if (!overrides.tmp) {
    const std::filesystem::path canonical = std::filesystem::canonical(service.tmp, error);
    if (error) throw std::runtime_error("cannot canonicalize " + service.tmp + ": " + error.message());
    service.tmp = canonical.string();
  }
  return service;
}

}  // namespace lazycode::util
