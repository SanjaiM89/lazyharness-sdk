#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "util/fs_util.hpp"

namespace lazycode::util::plugin_source_directory {

inline constexpr std::array<std::string_view, 2> names{"plugin", "plugins"};

// Discovers plugin targets under the `plugin` and `plugins` subdirectories of
// `directory`: source files and directories, plus symlinks resolving to a
// source file or any directory. Targets are sorted lexicographically.
std::vector<std::string> discover(const fs_util::Service &fs, const std::string &directory);

}  // namespace lazycode::util::plugin_source_directory
