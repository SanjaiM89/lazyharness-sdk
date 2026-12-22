#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>

#include "util/global_roots.hpp"

using namespace lazycode::util;

namespace {

std::string path(const std::string &base, const std::string &part) { return base + "/" + part; }

}  // namespace

TEST_CASE("uses XDG overrides", "[global-roots]") {
  const std::string root = path(std::filesystem::temp_directory_path().string(), "opencode-xdg-overrides");
  GlobalEnv env;
  env.dataHome = path(root, "data");
  env.cacheHome = path(root, "cache");
  env.configHome = path(root, "config");
  env.stateHome = path(root, "state");
  env.home = "/home/someone";
  env.tmpdir = std::filesystem::temp_directory_path().string();

  const GlobalRoots actual = roots("opencode", env);
  REQUIRE(actual.data == path(*env.dataHome, "opencode"));
  REQUIRE(actual.cache == path(*env.cacheHome, "opencode"));
  REQUIRE(actual.config == path(*env.configHome, "opencode"));
  REQUIRE(actual.state == path(*env.stateHome, "opencode"));
  REQUIRE(actual.tmp == path(env.tmpdir, "opencode"));
}

TEST_CASE("empty XDG overrides use home directory defaults", "[global-roots]") {
  const std::string home = path(std::filesystem::temp_directory_path().string(), "opencode-xdg-home");
  GlobalEnv env;
  env.dataHome = "";
  env.cacheHome = "";
  env.configHome = "";
  env.stateHome = "";
  env.home = home;
  env.tmpdir = std::filesystem::temp_directory_path().string();

  const GlobalRoots actual = roots("opencode", env);
  REQUIRE(actual.data == home + "/.local/share/opencode");
  REQUIRE(actual.cache == home + "/.cache/opencode");
  REQUIRE(actual.config == home + "/.config/opencode");
  REQUIRE(actual.state == home + "/.local/state/opencode");
  REQUIRE(actual.tmp == env.tmpdir + "/opencode");
}
