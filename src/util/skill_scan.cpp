#include "util/skill_scan.hpp"

#include <algorithm>
#include <filesystem>

namespace lazycode::util::skill_scan {
namespace {

bool endsWithMarkdown(const std::string &name) {
  return name.size() >= 3 && name.compare(name.size() - 3, 3, ".md") == 0;
}

struct QueueItem {
  std::string directory;
  int depth = 0;
};

struct Child {
  std::string name;
  std::string path;
  fs_util::DirectoryEntry::Type type = fs_util::DirectoryEntry::Type::Other;
};

}  // namespace

const std::vector<std::string> &ignore() {
  static const std::vector<std::string> patterns = [] {
    std::vector<std::string> out = fs_util::ignoreGlobs();
    out.push_back("**/.*");
    out.push_back("**/.*/**");
    return out;
  }();
  return patterns;
}

std::vector<std::string> scan(const std::string &root, const fs_util::Service &fs) {
  std::vector<std::string> files;
  std::vector<QueueItem> queue{{root, 0}};
  const std::vector<std::string> &ignored = fs_util::ignoredDirectories();

  for (size_t index = 0; index < queue.size(); ++index) {
    const QueueItem item = queue[index];
    std::vector<fs_util::DirectoryEntry> entries;
    try {
      entries = fs.readDirectoryEntries(item.directory);
    } catch (...) {
      entries.clear();
    }

    std::vector<Child> children;
    for (const fs_util::DirectoryEntry &entry : entries) {
      if (!entry.name.empty() && entry.name[0] == '.') continue;
      if (std::find(ignored.begin(), ignored.end(), entry.name) != ignored.end()) continue;
      const std::string target = (std::filesystem::path(item.directory) / entry.name).string();
      fs_util::DirectoryEntry::Type type = entry.type;
      if (type == fs_util::DirectoryEntry::Type::SymbolicLink) {
        try {
          type = fs.stat(target);
        } catch (...) {
          type = fs_util::DirectoryEntry::Type::Other;
        }
      }
      children.push_back(Child{.name = entry.name, .path = target, .type = type});
    }

    bool foundSkill = false;
    for (const Child &child : children) {
      if (child.type != fs_util::DirectoryEntry::Type::File || child.name != "SKILL.md") continue;
      files.push_back(child.path);
      foundSkill = true;
      break;
    }
    if (foundSkill) continue;

    if (item.depth == 0) {
      for (const Child &child : children) {
        if (child.type == fs_util::DirectoryEntry::Type::File && endsWithMarkdown(child.name)) {
          files.push_back(child.path);
        }
      }
    }

    if (item.depth < MAX_DEPTH) {
      for (const Child &child : children) {
        if (child.type == fs_util::DirectoryEntry::Type::Directory) {
          queue.push_back(QueueItem{.directory = child.path, .depth = item.depth + 1});
        }
      }
    }
  }

  std::sort(files.begin(), files.end());
  return files;
}

std::vector<std::string> scan(const std::string &root) {
  const fs_util::Service fs;
  return scan(root, fs);
}

}  // namespace lazycode::util::skill_scan
