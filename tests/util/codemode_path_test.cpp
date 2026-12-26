#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "util/codemode_path.hpp"

namespace {

using lazycode::util::media::PathFlavor;
using namespace lazycode::util::codemode_path;

}  // namespace

TEST_CASE("CodeModePath resolves the default working context from cwd, location and host rules",
          "[codemode-path]") {
  const WorkingDirectory cwd{"/session/dir", PathFlavor(false)};
  const auto fromCwd = workingContext(cwd, LocationWorkingDirectory{"/location", PathFlavor(true)});
  REQUIRE(fromCwd);
  CHECK(*fromCwd == cwd);

  const auto withEnvironmentRules =
      workingContext(std::nullopt, LocationWorkingDirectory{"/location", PathFlavor(true)});
  REQUIRE(withEnvironmentRules);
  CHECK(withEnvironmentRules->absolute == "/location");
  CHECK(withEnvironmentRules->rules.isWindows());

  const auto withHostRules = workingContext(std::nullopt, LocationWorkingDirectory{"/location", std::nullopt},
                                            PathFlavor(false));
  REQUIRE(withHostRules);
  CHECK(withHostRules->absolute == "/location");
  CHECK_FALSE(withHostRules->rules.isWindows());

  const auto missing = workingContext(std::nullopt, std::nullopt);
  REQUIRE_FALSE(missing);
  CHECK(missing.error().message() == "Code Mode path needs a Location.");
}

TEST_CASE("CodeModePath resolves and relativizes using the selected flavor", "[codemode-path]") {
  const WorkingDirectory host{"/repo", PathFlavor(false)};
  const Flavor defaultFlavor = flavor(FlavorKind::host, host);
  CHECK(resolve(defaultFlavor, {"a", "b"}) == "/repo/a/b");
  CHECK(resolve(defaultFlavor, {}) == "/repo");
  CHECK(resolve(defaultFlavor, {"a", "/abs", "b"}) == "/abs/b");
  CHECK(resolve(defaultFlavor, {"a", ""}) == "/repo/a");
  CHECK(relative(defaultFlavor, "a", "c") == "../c");
  CHECK(relative(defaultFlavor, "a", "a") == "");

  const WorkingDirectory windowsHost{"C:/repo", PathFlavor(true)};
  const Flavor windows = flavor(FlavorKind::host, windowsHost);
  CHECK(resolve(windows, {"a", "b"}) == "C:\\repo\\a\\b");
  CHECK(relative(windows, "a", "c") == "..\\c");

  // Fixed flavors ignore the session working directory and use their own root.
  const Flavor posix = flavor(FlavorKind::posix, windowsHost);
  CHECK(resolve(posix, {"a"}) == "/a");
  CHECK(relative(posix, "a", "c") == "../c");
  const Flavor win32 = flavor(FlavorKind::win32, host);
  CHECK(win32.rules.isWindows());
  CHECK(win32.directory == "\\");
  CHECK(resolve(win32, {"C:/base", "a"}).rfind("C:", 0) == 0);
}
