#include "util/config_watch.hpp"

#include <algorithm>
#include <filesystem>
#include <map>
#include <nlohmann/json.hpp>

#include "util/fs_util.hpp"

namespace lazycode::util::config_watch {
namespace {

namespace fs = std::filesystem;

std::string normalizeKey(const std::string &file) {
  std::string key = fs::path(file).lexically_normal().string();
  for (char &ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return key;
}

std::string dirname(const std::string &file) { return fs::path(file).parent_path().string(); }

std::string basename(const std::string &file) { return fs::path(file).filename().string(); }

std::string join(const std::string &root, const std::string &name) { return (fs::path(root) / name).string(); }

std::string watchKey(const WatchInput &input) {
  nlohmann::json value = {{"path", input.path}, {"type", input.type}};
  if (!input.names.empty()) value["names"] = input.names;
  if (!input.ignore.empty()) value["ignore"] = input.ignore;
  return value.dump();
}

}  // namespace

std::function<bool(const std::string &)> inputs(const Sources &sources, const std::set<std::string> &references,
                                                PathResolver realPath) {
  std::vector<std::string> roots;
  if (sources.system) roots.push_back(sources.system->path);
  if (sources.global) roots.push_back(*sources.global);
  for (const auto &root : sources.project) roots.push_back(root.path);

  std::vector<std::string> collected;
  collected.insert(collected.end(), roots.begin(), roots.end());
  for (const auto &root : roots) {
    for (const char *name : names) collected.push_back(join(root, name));
  }
  collected.insert(collected.end(), sources.direct.begin(), sources.direct.end());
  collected.insert(collected.end(), sources.claude.begin(), sources.claude.end());
  collected.insert(collected.end(), sources.agents.begin(), sources.agents.end());
  if (sources.explicitPath) collected.push_back(*sources.explicitPath);
  for (const auto &reference : references) {
    collected.push_back(reference);
    std::optional<std::string> real;
    if (realPath) {
      real = realPath(reference);
    } else {
      std::error_code error;
      const auto canonical = fs::canonical(reference, error);
      real = error ? std::optional<std::string>(reference) : std::optional<std::string>(canonical.string());
    }
    if (real) collected.push_back(*real);
  }

  auto paths = std::make_shared<std::set<std::string>>();
  for (const auto &entry : collected) paths->insert(normalizeKey(entry));
  return [paths](const std::string &file) { return paths->contains(normalizeKey(file)); };
}

std::vector<WatchInput> plan(const Sources &sources) {
  std::vector<std::string> directories;
  if (sources.system && sources.system->present) directories.push_back(sources.system->path);
  if (sources.global) directories.push_back(*sources.global);
  for (const auto &root : sources.project) {
    if (root.present) directories.push_back(root.path);
  }

  std::vector<std::string> files;
  if (sources.system) files.push_back(sources.system->path);
  files.insert(files.end(), sources.direct.begin(), sources.direct.end());
  for (const auto &root : sources.project) files.push_back(root.path);
  files.insert(files.end(), sources.claude.begin(), sources.claude.end());
  files.insert(files.end(), sources.agents.begin(), sources.agents.end());
  if (sources.explicitPath) files.push_back(*sources.explicitPath);

  // Keep a parent watch for each root so deletion/recreation is observable.
  std::vector<std::string> parentOrder;
  std::map<std::string, std::vector<std::string>> parentFiles;
  for (const auto &file : files) {
    bool covered = false;
    for (const auto &directory : directories) {
      if (file != directory && fs_util::contains(directory, file)) {
        covered = true;
        break;
      }
    }
    if (covered) continue;
    const std::string parent = dirname(file);
    if (!parentFiles.contains(parent)) parentOrder.push_back(parent);
    parentFiles[parent].push_back(file);
  }

  std::vector<WatchInput> out;
  std::set<std::string> seen;
  auto add = [&](WatchInput input) {
    const std::string key = watchKey(input);
    if (!seen.insert(key).second) return;
    out.push_back(std::move(input));
  };

  for (const auto &directory : directories) {
    add(WatchInput{directory, "directory", {}, fs_util::ignoreGlobs()});
  }
  for (const auto &parent : parentOrder) {
    std::set<std::string> unique;
    for (const auto &file : parentFiles[parent]) unique.insert(basename(file));
    add(WatchInput{parent, "entries", std::vector<std::string>(unique.begin(), unique.end()), {}});
  }
  return out;
}

}  // namespace lazycode::util::config_watch
