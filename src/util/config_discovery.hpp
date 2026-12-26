#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/config_host.hpp"

namespace lazycode::util::config_discovery {

// Eligible sources in priority order, including paths that may appear later.
// Mirrors ConfigDiscovery.Sources; config watching also consumes this shape.
struct Sources {
  struct System {
    std::string path;
    bool present = false;

    bool operator==(const System &) const = default;
  };
  std::optional<System> system;
  // macOS MDM managed preferences plist (`ai.opencode.managed`), when deployed.
  std::optional<std::string> preferences;
  // Read the Windows Group Policy registry key (`HKLM\SOFTWARE\Policies\opencode`).
  bool registry = false;
  std::optional<std::string> global;
  std::optional<std::string> explicitPath;
  std::vector<std::string> direct;
  std::vector<System> project;
  std::vector<std::string> claude;
  std::vector<std::string> agents;
};

inline constexpr const char *names[] = {"opencode.json", "opencode.jsonc"};

// Windows Group Policy key whose `Config` string value holds managed config;
// only administrators can write HKLM.
inline constexpr std::string_view registryKey = "HKLM\\SOFTWARE\\Policies\\opencode";

// Platform system configuration directory (`/Library/Application Support/opencode`,
// `/etc/opencode`, `C:\ProgramData\opencode`). The Linux C++ target defaults to
// `linux`; callers may name another platform and its Windows directory.
std::string systemDirectory(std::string_view platform = "linux",
                            std::string_view windowsDirectory = config_host::windowsDirectory());

// macOS MDM managed preferences plists, most specific first; the first one
// present wins. `user` must be exactly one safe path segment.
std::vector<std::string> preferencePaths(std::string_view user);

// Removes MDM payload metadata from `plutil -convert json` output.
// Non-object JSON is returned unchanged; malformed JSON throws.
std::string stripPreferenceMetadata(std::string_view json);

}  // namespace lazycode::util::config_discovery
