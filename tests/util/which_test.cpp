#include <catch2/catch_test_macros.hpp>

#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "util/which.hpp"

namespace {

namespace fs = std::filesystem;

struct TempDir {
  fs::path path;
  explicit TempDir(const std::string &tag) {
    path = fs::temp_directory_path() / ("lazycode-which-" + tag + "-" + std::to_string(::getpid()));
    std::error_code ignored;
    fs::remove_all(path, ignored);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
};

std::string cmd(const fs::path &dir, const std::string &name, bool executable = true) {
  const fs::path file = dir / name;
  {
    std::ofstream output(file);
    output << "#!/bin/sh\n";
  }
  ::chmod(file.c_str(), executable ? 0755 : 0644);
  return file.string();
}

std::map<std::string, std::string> env(const std::string &path) {
  return std::map<std::string, std::string>{{"PATH", path}};
}

}  // namespace

TEST_CASE("returns null when command is missing", "[core-util][which]") {
  REQUIRE_FALSE(lazycode::util::which::which("opencode-missing-command-for-test").has_value());
}

TEST_CASE("uses first PATH match", "[core-util][which]") {
  TempDir tmp("first");
  const fs::path a = tmp.path / "a";
  const fs::path b = tmp.path / "b";
  fs::create_directories(a);
  fs::create_directories(b);
  const auto first = cmd(a, "dupe");
  cmd(b, "dupe");
  const auto mapEnv = env(a.string() + ":" + b.string());
  const auto resolved = lazycode::util::which::which("dupe", &mapEnv);
  REQUIRE(resolved.has_value());
  REQUIRE(*resolved == first);
}

TEST_CASE("returns null for non-executable file on unix", "[core-util][which]") {
  TempDir tmp("noexec");
  const fs::path bin = tmp.path / "bin";
  fs::create_directories(bin);
  cmd(bin, "noexec", false);
  const auto mapEnv = env(bin.string());
  REQUIRE_FALSE(lazycode::util::which::which("noexec", &mapEnv).has_value());
}

TEST_CASE("uses PATHEXT on windows", "[core-util][which]") {
  SKIP("Windows-only behavior");
}

TEST_CASE("finds a Microsoft Store app execution alias on windows", "[core-util][which]") {
  SKIP("Windows-only behavior");
}

TEST_CASE("uses Windows Path casing fallback", "[core-util][which]") {
  SKIP("Windows-only behavior");
}
