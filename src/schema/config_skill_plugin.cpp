#include "schema/config_skill_plugin.hpp"

#include <algorithm>
#include <map>
#include <utility>
#include <variant>

#include "schema/skill_file.hpp"
#include "util/fs_util.hpp"
#include "util/media.hpp"
#include "util/skill_scan.hpp"
#include "util/url.hpp"

namespace lazycode::schema::config_skill_plugin {

namespace {

std::string dirname(const std::string &path) {
  if (path.empty()) return ".";
  const bool hasRoot = path.front() == '/';
  std::ptrdiff_t end = -1;
  bool matchedSlash = true;
  for (std::ptrdiff_t index = static_cast<std::ptrdiff_t>(path.size()) - 1; index >= 1; --index) {
    if (path[static_cast<size_t>(index)] == '/') {
      if (!matchedSlash) {
        end = index;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }
  if (end == -1) return hasRoot ? "/" : ".";
  if (hasRoot && end == 1) return "//";
  return path.substr(0, static_cast<size_t>(end));
}

std::string basename(const std::string &path) {
  return util::media::PathFlavor(false).basename(path);
}

bool isHttpUrl(const std::string &value) {
  const auto parsed = util::Url::parse(value);
  return parsed && (parsed->scheme() == "http" || parsed->scheme() == "https");
}

void addSource(std::vector<skill::Source> &result, skill::Source source) {
  for (const skill::Source &existing : result) {
    if (skill::equals(existing, source)) return;
  }
  result.push_back(std::move(source));
}

}  // namespace

std::vector<skill::Source> resolve(const std::vector<config::Entry> &entries, const std::string &home,
                                   const std::string &directory) {
  const util::media::PathFlavor flavor(false);
  std::vector<skill::Source> result;

  for (const config::Entry &entry : entries) {
    if (const auto *directoryEntry = std::get_if<config::Directory>(&entry)) {
      addSource(result, skill::DirectorySource{flavor.join({directoryEntry->path, "skill"})});
      addSource(result, skill::DirectorySource{flavor.join({directoryEntry->path, "skills"})});
    }
  }

  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document || !document->info.skills) continue;
    for (const std::string &item : *document->info.skills) {
      if (isHttpUrl(item)) {
        addSource(result, skill::UrlSource{item});
        continue;
      }
      const std::string expanded = item.starts_with("~/") ? flavor.join({home, item.substr(2)}) : item;
      const std::string path = flavor.isAbsolute(expanded) ? expanded : flavor.join({directory, expanded});
      addSource(result, skill::DirectorySource{path});
    }
  }
  return result;
}

std::optional<std::string> firstMissing(const std::string &target, const DirectoryCheck &isDir) {
  const std::string parent = dirname(target);
  if (parent == target) return std::nullopt;
  if (isDir(parent)) return target;
  return firstMissing(parent, isDir);
}

std::vector<std::string> compatibilityDirectories(const CompatibilityRoots &roots) {
  const util::media::PathFlavor flavor(false);
  std::vector<std::string> out;
  out.reserve(roots.claude.size() + roots.agents.size());
  for (const std::string &root : roots.claude) out.push_back(flavor.join({root, "skills"}));
  for (const std::string &root : roots.agents) out.push_back(flavor.join({root, "skills"}));
  return out;
}

bool isCompatibilitySource(const CompatibilityRoots &roots, const std::string &file) {
  const std::string name = basename(file);
  for (const std::string_view source : sourceDirectories) {
    if (name == source) return true;
  }
  for (const std::string &root : roots.claude) {
    if (util::fs_util::contains(root, file)) return true;
  }
  for (const std::string &root : roots.agents) {
    if (util::fs_util::contains(root, file)) return true;
  }
  return false;
}

LoadResult load(const skill::Source &source, const Pull &pull, const Scan &scan, const ReadFile &readFile) {
  LoadResult result;
  std::vector<std::string> directories;

  if (const auto *directory = std::get_if<skill::DirectorySource>(&source)) {
    directories.push_back(directory->path);
  } else if (const auto *url = std::get_if<skill::UrlSource>(&source)) {
    if (pull) {
      try {
        const auto pulled = pull(url->url);
        if (pulled) directories = *pulled;
      } catch (...) {
        directories.clear();
      }
    }
    if (directories.empty()) result.complete = false;
  } else {
    return result;
  }

  for (const std::string &directory : directories) {
    std::vector<std::string> files;
    if (scan) {
      files = scan(directory);
    } else {
      files = util::skill_scan::scan(directory);
    }
    for (const std::string &filepath : files) {
      const auto content = readFile ? readFile(filepath) : util::fs_util::readFileStringSafe(filepath);
      if (!content || content->empty()) continue;
      const auto parsed = skill_file::parse(directory, filepath, *content);
      if (const auto *value = std::get_if<skill_file::Parsed>(&parsed)) {
        result.skills.push_back(value->skill);
      }
    }
  }
  return result;
}

LoadResult loadAll(const std::vector<skill::Source> &sources, const Pull &pull, const Scan &scan,
                   const ReadFile &readFile) {
  LoadResult result;
  std::map<std::string, size_t> positions;

  for (const skill::Source &source : sources) {
    const LoadResult loaded = load(source, pull, scan, readFile);
    result.complete = result.complete && loaded.complete;
    for (const skill::Info &skill : loaded.skills) {
      const auto existing = positions.find(skill.id);
      if (existing == positions.end()) {
        positions.emplace(skill.id, result.skills.size());
        result.skills.push_back(skill);
      } else {
        result.skills[existing->second] = skill;
      }
    }
  }
  return result;
}

}  // namespace lazycode::schema::config_skill_plugin
