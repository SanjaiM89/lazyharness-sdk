#pragma once

#include <string>
#include <vector>

#include "schema/config.hpp"

namespace lazycode::schema::config::entry_observer {

// Matches anything at or under `<root>/<name>` for a config directory entry.
// No file-suffix check: directory-level events such as renames carry no
// per-file paths.
bool isDirectorySource(const std::vector<Entry> &entries, const std::string &file,
                       const std::vector<std::string> &names);

}  // namespace lazycode::schema::config::entry_observer
