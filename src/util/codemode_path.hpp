#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "util/media.hpp"
#include "util/result.hpp"

namespace lazycode::util::codemode_path {

// The session's effective working directory and its path rules.
struct WorkingDirectory {
  std::string absolute;
  media::PathFlavor rules{false};

  bool operator==(const WorkingDirectory &) const = default;
};

// The Location fallback when no working directory is set: its directory and,
// when available, its environment's path rules instead of the host's.
struct LocationWorkingDirectory {
  std::string directory;
  std::optional<media::PathFlavor> environmentRules;

  bool operator==(const LocationWorkingDirectory &) const = default;
};

struct MissingLocation {
  static constexpr std::string_view type = "Error";

  std::string message() const { return "Code Mode path needs a Location."; }

  bool operator==(const MissingLocation &) const = default;
};

// Resolves the default path flavor's context: the session cwd wins, then a
// Location's directory with its environment rules (or host rules), otherwise
// the upstream defect.
Result<WorkingDirectory, MissingLocation> workingContext(
    const std::optional<WorkingDirectory> &cwd,
    const std::optional<LocationWorkingDirectory> &location,
    media::PathFlavor hostRules = media::PathFlavor(false));

enum class FlavorKind { host, posix, win32 };

struct Flavor {
  media::PathFlavor rules{false};
  std::string directory;

  bool operator==(const Flavor &) const = default;
};

// The host flavor follows the working context; the posix and win32 flavors
// resolve from their own roots instead of the possibly foreign session cwd.
Flavor flavor(FlavorKind kind, const WorkingDirectory &hostContext);

// Path flavor `resolve`: parts are resolved against the flavor directory and
// an absolute part resets the accumulated path.
std::string resolve(const Flavor &flavor, const std::vector<std::string> &parts);

// Path flavor `relative`: both paths are resolved against the directory first.
std::string relative(const Flavor &flavor, std::string_view from, std::string_view to);

}  // namespace lazycode::util::codemode_path
