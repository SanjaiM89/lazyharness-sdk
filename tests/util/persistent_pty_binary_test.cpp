#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/persistent_pty_binary.hpp"
#include "util/private_executable.hpp"

namespace {

namespace ppb = lazycode::util::persistent_pty_binary;
namespace fs = std::filesystem;

struct TempDir {
  fs::path path;
  explicit TempDir(const std::string &tag) {
    path = fs::temp_directory_path() / ("lazycode-" + tag + "-" + std::to_string(::getpid()));
    std::error_code ignored;
    fs::remove_all(path, ignored);
    fs::create_directories(path);
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
};

struct ScopedEnv {
  std::optional<std::string> previous;
  ScopedEnv() {
    if (const char *value = std::getenv("OPENCODE_PTY_BIN")) previous = std::string(value);
  }
  ~ScopedEnv() {
    if (previous)
      ::setenv("OPENCODE_PTY_BIN", previous->c_str(), 1);
    else
      ::unsetenv("OPENCODE_PTY_BIN");
  }
};

}  // namespace

TEST_CASE("persistent pty node and workerd binary resolution", "[util][persistent-pty-binary]") {
  CHECK(ppb::nodeAvailable);
  CHECK(ppb::bunAvailable);
  CHECK_FALSE(ppb::workerdAvailable);

  CHECK(ppb::resolveNode(std::nullopt) == "opencode-pty");
  CHECK(ppb::resolveNode(std::string("")) == "opencode-pty");
  CHECK(ppb::resolveNode(std::string("/opt/opencode-pty")) == "/opt/opencode-pty");

  ScopedEnv env;
  ::unsetenv("OPENCODE_PTY_BIN");
  CHECK(ppb::resolveNode() == "opencode-pty");
  CHECK_FALSE(ppb::processEnvironmentOverride().has_value());
  ::setenv("OPENCODE_PTY_BIN", "/usr/local/bin/opencode-pty", 1);
  CHECK(ppb::processEnvironmentOverride() == std::optional<std::string>("/usr/local/bin/opencode-pty"));
  CHECK(ppb::resolveNode() == "/usr/local/bin/opencode-pty");

  try {
    (void)ppb::resolveWorkerd();
    FAIL("expected workerd resolution to fail");
  } catch (const std::runtime_error &error) {
    CHECK(std::string(error.what()) == "Persistent PTYs are unavailable in this runtime");
  }
}

TEST_CASE("persistent pty bun resolution picks overrides, asset path and embedded install",
          "[util][persistent-pty-binary]") {
  const ppb::Asset absent = std::monostate{};
  const ppb::Asset path = std::string("/bundled/opencode-pty");

  CHECK(ppb::resolveBun("/bin", absent, std::nullopt) == "opencode-pty");
  CHECK(ppb::resolveBun("/bin", std::string(""), std::nullopt) == "opencode-pty");
  CHECK(ppb::resolveBun("/bin", path, std::nullopt) == "/bundled/opencode-pty");
  CHECK(ppb::resolveBun("/bin", path, std::string("")) == "/bundled/opencode-pty");
  CHECK(ppb::resolveBun("/bin", path, std::string("/override/opencode-pty")) == "/override/opencode-pty");

  ScopedEnv env;
  ::setenv("OPENCODE_PTY_BIN", "/env/opencode-pty", 1);
  CHECK(ppb::resolveBun("/bin", absent) == "/env/opencode-pty");
  ::unsetenv("OPENCODE_PTY_BIN");
  CHECK(ppb::resolveBun("/bin", path) == "/bundled/opencode-pty");

  TempDir tmp("pty-binary");
  const std::string payload = "#!/bin/sh\necho pty\n";
  const std::vector<std::uint8_t> bytes(payload.begin(), payload.end());
  const std::string digest = lazycode::util::private_executable::sha256(bytes);
  const ppb::EmbeddedAsset embedded{"/embedded/opencode-pty", "1.2.3", digest};

  int reads = 0;
  const std::string installed = ppb::resolveBun(
      tmp.path.string(), ppb::Asset(embedded), std::nullopt,
      [&] {
        ++reads;
        return bytes;
      });
  CHECK(reads == 1);
  const fs::path expectedDir =
      tmp.path / "opencode-pty" / ("1.2.3-" + digest.substr(0, 16)) / "opencode-pty";
  CHECK(fs::path(installed) == expectedDir);
  std::ifstream input(installed, std::ios::binary);
  std::vector<std::uint8_t> written((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  CHECK(written == bytes);

  reads = 0;
  const std::string reused = ppb::resolveBun(
      tmp.path.string(), ppb::Asset(embedded), std::nullopt,
      [&] {
        ++reads;
        throw std::runtime_error("should not re-read a valid install");
        return std::vector<std::uint8_t>{};
      });
  CHECK(reads == 0);
  CHECK(reused == installed);
}
