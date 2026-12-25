#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lazycode::util::config_watch {

// Mirrors ConfigDiscovery.Sources for the inputs that config watching needs.
struct Sources {
  struct System {
    std::string path;
    bool present = false;
  };
  std::optional<System> system;
  std::optional<std::string> preferences;
  bool registry = false;
  std::optional<std::string> global;
  std::optional<std::string> explicitPath;
  std::vector<std::string> direct;
  std::vector<System> project;
  std::vector<std::string> claude;
  std::vector<std::string> agents;
};

inline constexpr const char *names[] = {"opencode.json", "opencode.jsonc"};

struct WatchInput {
  std::string path;
  std::string type;  // "directory" or "entries"
  std::vector<std::string> names;
  std::vector<std::string> ignore;

  bool operator==(const WatchInput &) const = default;
};

// Returns a predicate for paths whose content or presence feeds loaded config.
// `realPath` mirrors FSUtil.realPath; when absent, canonical paths are resolved
// from the filesystem and failures fall back to the original reference.
using PathResolver = std::function<std::optional<std::string>(const std::string &)>;
std::function<bool(const std::string &)> inputs(const Sources &sources, const std::set<std::string> &references,
                                                PathResolver realPath = {});

// Watch targets: directory watches for present roots and entry watches for
// missing candidates (or candidates outside watched directories).
std::vector<WatchInput> plan(const Sources &sources);

}  // namespace lazycode::util::config_watch
