#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "util/filesystem_protected.hpp"
#include "util/global_roots.hpp"

using namespace lazycode::util;

TEST_CASE("protected home matches lexical path resolution") {
  CHECK(filesystem_protected::isHomeIn("/Users/me", "/Users/me", "/tmp/work"));
  CHECK(filesystem_protected::isHomeIn("/Users/me/", "/Users/me", "/tmp/work"));
  CHECK(filesystem_protected::isHomeIn("/Users/me/Documents/..", "/Users/me", "/tmp/work"));
  CHECK_FALSE(filesystem_protected::isHomeIn("/Users/me/Documents", "/Users/me", "/tmp/work"));
  CHECK_FALSE(filesystem_protected::isHomeIn("/Users/other", "/Users/me", "/tmp/work"));
  // Relative paths resolve against the working directory.
  CHECK(filesystem_protected::isHomeIn(".", "/Users/me", "/Users/me"));
  CHECK_FALSE(filesystem_protected::isHomeIn(".", "/Users/me", "/tmp/work"));
  CHECK(filesystem_protected::isHomeIn("..", "/Users/me", "/Users/me/sub"));
  CHECK(filesystem_protected::isHomeIn("/", "/", "/tmp/work"));
  CHECK_FALSE(filesystem_protected::isHomeIn("/", "/Users/me", "/tmp/work"));
  // Empty home cannot match a directory.
  CHECK_FALSE(filesystem_protected::isHomeIn("/", "", "/tmp/work"));
}

TEST_CASE("protected home reads the process home") {
  const std::string home = processEnv().home;
  if (!home.empty()) {
    CHECK(filesystem_protected::isHome(home));
    CHECK(filesystem_protected::isHome(home + "/"));
    CHECK_FALSE(filesystem_protected::isHome(home + "/nested"));
  }
}

TEST_CASE("protected names follow the platform") {
  const std::vector<std::string> darwin = {"Music",     "Pictures", "Movies", "Downloads", "Desktop",
                                           "Documents", "Public",   "Applications", "Library"};
  const std::vector<std::string> win32 = {"AppData", "Downloads", "Desktop", "Documents",
                                          "Pictures", "Music",    "Videos", "OneDrive"};
  CHECK(filesystem_protected::namesForPlatform("darwin") == darwin);
  CHECK(filesystem_protected::namesForPlatform("win32") == win32);
  CHECK(filesystem_protected::namesForPlatform("linux").empty());
  CHECK(filesystem_protected::namesForPlatform("freebsd").empty());
#if defined(__APPLE__)
  CHECK(filesystem_protected::names() == darwin);
#elif defined(_WIN32)
  CHECK(filesystem_protected::names() == win32);
#else
  CHECK(filesystem_protected::names().empty());
#endif
}
