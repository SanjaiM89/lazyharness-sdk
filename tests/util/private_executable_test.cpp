#include <catch2/catch_test_macros.hpp>

#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "util/private_executable.hpp"

namespace {

namespace pe = lazycode::util::private_executable;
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

std::vector<std::uint8_t> fixtureBytes() {
  const std::string text = "#!/bin/sh\necho ok\n";
  return std::vector<std::uint8_t>(text.begin(), text.end());
}

pe::InstallInput installInput(const fs::path &root, bool replaceInvalid = false) {
  const auto bytes = fixtureBytes();
  return pe::InstallInput{
      .root = root.string(),
      .name = "tool",
      .version = "1.0.0",
      .sha256 = pe::sha256(bytes),
      .read = [] { return fixtureBytes(); },
      .replaceInvalid = replaceInvalid,
  };
}

}  // namespace

TEST_CASE("installs into a version and hash folder and reuses a valid copy",
          "[core-util][private-executable]") {
  TempDir tmp("private-exec");
  const auto installed = pe::install(installInput(tmp.path / "tool"));
  const std::string expectedDir =
      (fs::path("tool") / ("1.0.0-" + pe::sha256(fixtureBytes()).substr(0, 16))).string();
  REQUIRE(fs::path(installed).parent_path().lexically_relative(tmp.path).string() == expectedDir);
  auto reuse = installInput(tmp.path / "tool");
  reuse.read = []() -> std::vector<std::uint8_t> { throw std::runtime_error("read"); };
  REQUIRE(pe::install(reuse) == installed);
}

TEST_CASE("reinstalls a corrupted copy only when asked", "[core-util][private-executable]") {
  TempDir tmp("private-exec");
  const auto installed = pe::install(installInput(tmp.path / "tool"));
  {
    std::ofstream output(installed, std::ios::binary | std::ios::trunc);
    output << "corrupt";
  }
  try {
    pe::install(installInput(tmp.path / "tool"));
    FAIL("expected a checksum failure");
  } catch (const std::runtime_error &error) {
    REQUIRE(std::string(error.what()).find("Cached tool checksum mismatch") != std::string::npos);
  }
  REQUIRE(pe::install(installInput(tmp.path / "tool", true)) == installed);
  std::ifstream input(installed, std::ios::binary);
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  REQUIRE(bytes == fixtureBytes());
}

TEST_CASE("rejects embedded bytes that don't match their hash", "[core-util][private-executable]") {
  TempDir tmp("private-exec");
  auto input = installInput(tmp.path / "tool");
  input.read = [] {
    const std::string other = "other";
    return std::vector<std::uint8_t>(other.begin(), other.end());
  };
  try {
    pe::install(input);
    FAIL("expected a checksum failure");
  } catch (const std::runtime_error &error) {
    REQUIRE(std::string(error.what()).find("Embedded tool checksum mismatch") != std::string::npos);
  }
}
