#include "util/config_discovery.hpp"

#include <array>

#include <nlohmann/json.hpp>

#include "util/media.hpp"

namespace lazycode::util::config_discovery {
namespace {

bool isSeparator(char value) { return value == '/' || value == '\\'; }

bool isAsciiLetter(char value) {
  return (value >= 'A' && value <= 'Z') || (value >= 'a' && value <= 'z');
}

// Node path.win32.parse(...).root: the drive, UNC share or rooted separator.
std::string windowsRoot(std::string_view path) {
  if (path.size() >= 3 && isAsciiLetter(path[0]) && path[1] == ':' && isSeparator(path[2])) {
    return std::string(path.substr(0, 3));
  }
  if (path.size() >= 2 && isSeparator(path[0]) && isSeparator(path[1])) {
    size_t index = 2;
    while (index < path.size() && isSeparator(path[index])) ++index;
    const size_t serverStart = index;
    while (index < path.size() && !isSeparator(path[index])) ++index;
    if (index == serverStart) return std::string(1, path[0]);
    const std::string server(path.substr(serverStart, index - serverStart));
    while (index < path.size() && isSeparator(path[index])) ++index;
    const size_t shareStart = index;
    while (index < path.size() && !isSeparator(path[index])) ++index;
    if (index == shareStart) return std::string(1, path[0]);
    return "\\\\" + server + "\\" + std::string(path.substr(shareStart, index - shareStart)) + "\\";
  }
  if (!path.empty() && isSeparator(path[0])) return std::string(1, path[0]);
  return {};
}

}  // namespace

std::string systemDirectory(std::string_view platform, std::string_view windowsDirectory) {
  if (platform == "darwin") return "/Library/Application Support/opencode";
  // ProgramData on the drive Windows runs from, never %ProgramData%: whoever
  // launches OpenCode sets its environment, and managed policy must not follow it.
  if (platform == "win32") {
    return media::PathFlavor(true).join({windowsRoot(windowsDirectory), "ProgramData", "opencode"});
  }
  return "/etc/opencode";
}

std::vector<std::string> preferencePaths(std::string_view user) {
  const std::string machine = "/Library/Managed Preferences/ai.opencode.managed.plist";
  // Anything but one path segment could point the per-user plist outside
  // Managed Preferences.
  if (user.empty() || user == "." || user == ".." || user.find('/') != std::string_view::npos ||
      user.find('\0') != std::string_view::npos) {
    return {machine};
  }
  return {"/Library/Managed Preferences/" + std::string(user) + "/ai.opencode.managed.plist", machine};
}

std::string stripPreferenceMetadata(std::string_view json) {
  const auto parsed = nlohmann::ordered_json::parse(json.begin(), json.end());
  if (!parsed.is_object()) return std::string(json);

  static constexpr std::array<std::string_view, 6> preferenceMetadata = {
      "PayloadDisplayName", "PayloadIdentifier", "PayloadType",
      "PayloadUUID",        "PayloadVersion",    "_manualProfile",
  };
  nlohmann::ordered_json out = nlohmann::ordered_json::object();
  for (auto it = parsed.begin(); it != parsed.end(); ++it) {
    bool metadata = false;
    for (const auto key : preferenceMetadata) {
      if (it.key() == key) {
        metadata = true;
        break;
      }
    }
    if (!metadata) out[it.key()] = it.value();
  }
  return out.dump();
}

}  // namespace lazycode::util::config_discovery
