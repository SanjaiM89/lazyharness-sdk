#include "schema/config/entry_observer.hpp"

#include <filesystem>

#include "util/fs_util.hpp"

namespace lazycode::schema::config::entry_observer {

namespace {

// Node path.join for the POSIX target: concatenate segments, then normalize.
std::string joinPath(const std::string &base, const std::string &name) {
  if (base.empty()) return std::filesystem::path(name).lexically_normal().generic_string();
  std::string joined = base;
  if (joined.back() != '/') joined += '/';
  joined += name;
  return std::filesystem::path(joined).lexically_normal().generic_string();
}

}  // namespace

bool isDirectorySource(const std::vector<Entry> &entries, const std::string &file,
                       const std::vector<std::string> &names) {
  for (const Entry &entry : entries) {
    const auto *directory = std::get_if<Directory>(&entry);
    if (!directory) continue;
    for (const std::string &name : names) {
      if (util::fs_util::contains(joinPath(directory->path, name), file)) return true;
    }
  }
  return false;
}

}  // namespace lazycode::schema::config::entry_observer
