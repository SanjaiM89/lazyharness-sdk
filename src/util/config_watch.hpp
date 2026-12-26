#pragma once

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "util/config_discovery.hpp"

namespace lazycode::util::config_watch {

using config_discovery::Sources;
using config_discovery::names;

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
