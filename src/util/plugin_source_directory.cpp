#include "util/plugin_source_directory.hpp"

#include <algorithm>
#include <filesystem>

namespace lazycode::util::plugin_source_directory {
namespace {

std::string joinPath(const std::string &base, std::string_view child) {
  return (std::filesystem::path(base) / std::string(child)).string();
}

bool isSourceFile(const std::string &target) {
  return target.ends_with(".ts") || target.ends_with(".js");
}

struct Child {
  fs_util::DirectoryEntry entry;
  std::string target;
};

}  // namespace

std::vector<std::string> discover(const fs_util::Service &fs, const std::string &directory) {
  std::vector<Child> children;
  for (const std::string_view source : names) {
    const std::string sourceDirectory = joinPath(directory, source);
    std::vector<fs_util::DirectoryEntry> entries;
    try {
      entries = fs.readDirectoryEntries(sourceDirectory);
    } catch (const fs_util::PlatformError &) {
      entries.clear();
    }
    for (auto &entry : entries) {
      std::string target = joinPath(sourceDirectory, entry.name);
      children.push_back(Child{.entry = std::move(entry), .target = std::move(target)});
    }
  }

  std::sort(children.begin(), children.end(),
            [](const Child &a, const Child &b) { return a.target < b.target; });

  std::vector<std::string> targets;
  for (const Child &child : children) {
    const bool source = isSourceFile(child.target);
    switch (child.entry.type) {
      case fs_util::DirectoryEntry::Type::File:
        if (source) targets.push_back(child.target);
        break;
      case fs_util::DirectoryEntry::Type::Directory:
        targets.push_back(child.target);
        break;
      case fs_util::DirectoryEntry::Type::SymbolicLink:
        if (source && fs.isFile(child.target)) {
          targets.push_back(child.target);
        } else if (fs.isDir(child.target)) {
          targets.push_back(child.target);
        }
        break;
      case fs_util::DirectoryEntry::Type::Other:
        break;
    }
  }
  return targets;
}

}  // namespace lazycode::util::plugin_source_directory
