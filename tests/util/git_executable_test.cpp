#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <string>
#include <vector>

#include "util/git_executable.hpp"

namespace {

using lazycode::util::darwinDeveloperDirs;
using lazycode::util::GitExecutableOptions;
using lazycode::util::resolveGitExecutable;

}  // namespace

TEST_CASE("uses an absolute executable on Windows", "[core-util][git-executable]") {
  const std::string expected =
      std::filesystem::absolute("bin/git.exe").lexically_normal().string();
  REQUIRE(resolveGitExecutable("win32", "bin/git.exe") == expected);
}

TEST_CASE("uses a non-shim PATH executable on macOS without probing developer directories",
          "[core-util][git-executable]") {
  int calls = 0;
  GitExecutableOptions options;
  options.developerDirs = std::vector<std::string>{"/Library/Developer/CommandLineTools"};
  options.exists = [&calls](const std::string &) {
    ++calls;
    return true;
  };
  const auto resolved = resolveGitExecutable("darwin", "/opt/homebrew/bin/git", options);
  REQUIRE(resolved == "/opt/homebrew/bin/git");
  REQUIRE(calls == 0);
}

TEST_CASE("resolves the Apple shim on macOS from developer directories",
          "[core-util][git-executable]") {
  GitExecutableOptions options;
  options.developerDirs = std::vector<std::string>{"/Applications/Xcode.app/Contents/Developer",
                                                   "/Library/Developer/CommandLineTools"};
  options.exists = [](const std::string &file) {
    return file == "/Library/Developer/CommandLineTools/usr/bin/git";
  };
  REQUIRE(resolveGitExecutable("darwin", "/usr/bin/git", options) ==
          "/Library/Developer/CommandLineTools/usr/bin/git");
}

TEST_CASE("falls back to PATH lookup on macOS when no developer tools exist or candidate is invalid",
          "[core-util][git-executable]") {
  GitExecutableOptions missing;
  missing.developerDirs = std::vector<std::string>{"/Applications/Xcode.app/Contents/Developer",
                                                   "/Library/Developer/CommandLineTools"};
  missing.exists = [](const std::string &) { return false; };
  REQUIRE(resolveGitExecutable("darwin", "/usr/bin/git", missing) == "git");

  GitExecutableOptions relative;
  relative.developerDirs = std::vector<std::string>{"relative/dir"};
  relative.exists = [](const std::string &) { return true; };
  REQUIRE(resolveGitExecutable("darwin", "/usr/bin/git", relative) == "git");

  GitExecutableOptions root;
  root.developerDirs = std::vector<std::string>{"/"};
  root.exists = [](const std::string &) { return true; };
  REQUIRE(resolveGitExecutable("darwin", "/usr/bin/git", root) == "git");

  GitExecutableOptions none;
  none.developerDirs = std::vector<std::string>{"/Library/Developer/CommandLineTools"};
  none.exists = [](const std::string &) { return true; };
  REQUIRE(resolveGitExecutable("darwin", std::nullopt, none) == "git");
}

TEST_CASE("orders macOS developer directory candidates by DEVELOPER_DIR then xcode-select link",
          "[core-util][git-executable]") {
  REQUIRE(darwinDeveloperDirs("/Custom/Developer", [](const std::string &) {
            return std::optional<std::string>("/Library/Developer/CommandLineTools");
          }) == std::vector<std::string>{"/Custom/Developer"});
  REQUIRE(darwinDeveloperDirs("", [](const std::string &) {
            return std::optional<std::string>("/Applications/Xcode-beta.app/Contents/Developer");
          }) == std::vector<std::string>{"/Applications/Xcode-beta.app/Contents/Developer",
                                         "/Applications/Xcode.app/Contents/Developer",
                                         "/Library/Developer/CommandLineTools"});
  REQUIRE(darwinDeveloperDirs(std::nullopt, [](const std::string &) {
            return std::optional<std::string>();
          }) == std::vector<std::string>{"/Applications/Xcode.app/Contents/Developer",
                                         "/Library/Developer/CommandLineTools"});
}

TEST_CASE("leaves lookup to the process on Linux", "[core-util][git-executable]") {
  REQUIRE(resolveGitExecutable("linux", "/usr/bin/git") == "git");
}

TEST_CASE("falls back to PATH lookup when Git is unresolved", "[core-util][git-executable]") {
  REQUIRE(resolveGitExecutable("win32", std::nullopt) == "git");
}
