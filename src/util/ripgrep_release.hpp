#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::util::ripgrep_release {

inline constexpr std::string_view VERSION = "16.0.0";

struct PlatformConfig {
  std::string platform;
  std::string extension;
  std::string sha256;

  bool operator==(const PlatformConfig &) const = default;
};

// Release asset coordinates by `<arch>-<platform>[-musl]` key, pinned to the
// SHA-256 published alongside each ripgrep 16.0.0 asset.
const std::map<std::string, PlatformConfig> &platforms();
const PlatformConfig *platform(std::string_view key);

struct Extraction {
  std::string command;
  std::vector<std::string> args;

  bool operator==(const Extraction &) const = default;
};

// The command that unpacks a release asset into `dir`, run with `dir` as its
// working directory. Windows hosts use the bsdtar in System32 (called by path
// so Git's GNU tar on PATH is not picked) and only pass the archive name
// relative to `dir`. On Windows `systemRoot` defaults to the SystemRoot
// environment variable, then `C:\Windows`.
Extraction extraction(const std::string &archive, const std::string &dir, std::string_view extension,
                      bool windows = false, std::optional<std::string> systemRoot = std::nullopt);

}  // namespace lazycode::util::ripgrep_release
