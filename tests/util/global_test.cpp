#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <string>

#include "util/global.hpp"

using namespace lazycode::util;

namespace {

struct TempRoot {
  std::string path;
  TempRoot() {
    path = (std::filesystem::temp_directory_path() / std::filesystem::path("opencode-global-" + std::to_string(::getpid()) + "-" +
                                                                             std::to_string(counter()++)))
               .string();
    std::filesystem::create_directories(path);
  }
  ~TempRoot() {
    std::error_code error;
    std::filesystem::remove_all(path, error);
  }
  static int &counter() {
    static int value = 0;
    return value;
  }
};

GlobalEnv envWith(const std::string &root) {
  GlobalEnv env;
  env.dataHome = root + "/data";
  env.cacheHome = root + "/cache";
  env.configHome = root + "/config";
  env.stateHome = root + "/state";
  env.home = root + "/home";
  env.tmpdir = root + "/tmpdir";
  return env;
}

}  // namespace

TEST_CASE("importing the module does not create directories", "[global]") {
  const TempRoot root;
  const GlobalEnv env = envWith(root.path);
  const GlobalPaths paths = globalPaths(env);
  REQUIRE(paths.tmp == root.path + "/tmpdir/opencode");
  for (const std::string &directory : {root.path + "/data", root.path + "/cache", root.path + "/config",
                                       root.path + "/state", root.path + "/tmpdir"}) {
    REQUIRE_FALSE(std::filesystem::exists(directory + "/opencode"));
  }
}

TEST_CASE("building layerWith creates service directories and preserves an explicit tmp", "[global]") {
  const TempRoot root;
  const GlobalEnv env = envWith(root.path);
  GlobalOverrides overrides;
  overrides.data = root.path + "/data";
  overrides.config = root.path + "/config";
  overrides.state = root.path + "/state";
  overrides.log = root.path + "/log";
  overrides.bin = root.path + "/bin";
  overrides.repos = root.path + "/repos";
  overrides.tmp = root.path + "/nested/../tmp";

  const GlobalService service = acquireGlobal(globalPaths(env), overrides);
  const std::vector<std::string> directories = {*overrides.data, *overrides.config, *overrides.state,
                                               *overrides.log,  *overrides.bin,    *overrides.repos,
                                               *overrides.tmp};
  for (const std::string &directory : directories) REQUIRE(std::filesystem::is_directory(directory));
  REQUIRE(service.tmp == *overrides.tmp);
}

TEST_CASE("building a layer with default tmp creates and canonicalizes it", "[global]") {
  const TempRoot root;
  const GlobalEnv env = envWith(root.path);
  const GlobalService service = acquireGlobal(globalPaths(env), {});
  REQUIRE(service.tmp == std::filesystem::canonical(root.path + "/tmpdir/opencode").string());
  for (const std::string &directory : {root.path + "/data/opencode", root.path + "/cache/opencode/bin",
                                       root.path + "/config/opencode", root.path + "/state/opencode",
                                       root.path + "/data/opencode/log", root.path + "/data/opencode/repos",
                                       root.path + "/tmpdir/opencode"}) {
    REQUIRE(std::filesystem::is_directory(directory));
  }
}
