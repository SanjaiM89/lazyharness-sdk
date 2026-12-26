#include "schema/config_source_plugin.hpp"

#include <cstddef>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>
#include <variant>

#include "util/media.hpp"
#include "util/path.hpp"
#include "util/plugin_source_directory.hpp"

namespace lazycode::schema::config_source_plugin {

namespace {

const util::media::PathFlavor &flavor() {
  static const util::media::PathFlavor value(false);
  return value;
}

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

}  // namespace

Operation parse(const config::plugin::Plugin &input) {
  if (const auto *value = std::get_if<std::string>(&input)) {
    if (!value->starts_with("-")) return Operation{OperationType::add, *value, {}, std::nullopt};
    if (value->size() == 1) throw std::runtime_error("Plugin remove operation requires a target");
    return Operation{OperationType::remove, value->substr(1), {}, std::nullopt};
  }
  const auto &entry = std::get<config::plugin::Entry>(input);
  Operation out;
  out.type = OperationType::add;
  out.target = entry.package;
  if (entry.options) out.options = *entry.options;
  return out;
}

Operation resolveTarget(const Operation &operation, const std::string &directory) {
  if (operation.type == OperationType::remove) return operation;
  Operation out = operation;
  if (operation.target.starts_with("file://")) {
    const auto file = util::media::fileURLPath(operation.target);
    if (!file) throw std::runtime_error("Invalid file URL plugin target: " + operation.target);
    out.target = *file;
  } else if (operation.target.starts_with("./") || operation.target.starts_with("../")) {
    out.target = flavor().resolve(directory, operation.target);
  }
  return out;
}

std::vector<Operation> configuredOperations(const std::vector<config::Entry> &entries,
                                            const std::string &locationDirectory, const IsFile &isFile) {
  std::vector<Operation> out;
  for (const config::Entry &entry : entries) {
    const auto *document = std::get_if<config::Document>(&entry);
    if (!document || !document->info.plugins) continue;
    const std::string directory = document->path ? dirname(*document->path) : locationDirectory;
    for (const config::plugin::Plugin &plugin : *document->info.plugins) {
      Operation operation = resolveTarget(parse(plugin), directory);
      if (operation.type == OperationType::add && flavor().isAbsolute(operation.target)) {
        const bool file = isFile ? isFile(operation.target) : util::fs_util::isFile(operation.target);
        if (file) continue;
      }
      out.push_back(std::move(operation));
    }
  }
  return out;
}

std::vector<SourceItem> discover(const std::vector<config::Entry> &entries, const util::fs_util::Service &fs) {
  std::vector<SourceItem> out;
  for (const config::Entry &entry : entries) {
    const auto *directory = std::get_if<config::Directory>(&entry);
    if (!directory) continue;
    for (const std::string &target : util::plugin_source_directory::discover(fs, directory->path)) {
      out.push_back(SourceItem{directory->path, Operation{OperationType::add, target, {}, std::nullopt}});
    }
  }
  return out;
}

std::vector<Operation> shadowNestedWorktree(const ShadowContext &context, const std::vector<SourceItem> &items,
                                           const Resolve &resolve) {
  const auto keepAll = [&items]() {
    std::vector<Operation> out;
    out.reserve(items.size());
    for (const SourceItem &item : items) out.push_back(item.operation);
    return out;
  };

  if (!context.git || context.projectCanonical == context.projectDirectory) return keepAll();

  const Resolve resolver = resolve ? resolve : Resolve(util::fs_util::resolve);
  const std::string canonical = resolver(context.projectCanonical);
  const std::string worktree = resolver(context.projectDirectory);
  if (util::sameDirectory(canonical, worktree) || !util::containsDirectory(canonical, worktree)) return keepAll();

  std::set<std::string> opencodeRoots;
  for (const SourceItem &item : items) {
    if (flavor().basename(item.root) == ".opencode") opencodeRoots.insert(item.root);
  }
  std::map<std::string, std::string> roots;
  for (const std::string &root : opencodeRoots) roots.emplace(root, resolver(dirname(root)));

  std::set<std::string> shadowed;
  for (const SourceItem &item : items) {
    const auto parent = roots.find(item.root);
    if (parent != roots.end() && util::sameDirectory(parent->second, worktree)) {
      shadowed.insert(flavor().relative(item.root, item.operation.target));
    }
  }

  std::vector<Operation> out;
  for (const SourceItem &item : items) {
    const auto parent = roots.find(item.root);
    if (parent != roots.end() && util::sameDirectory(parent->second, canonical) && shadowed.contains(flavor().relative(item.root, item.operation.target))) {
      continue;
    }
    out.push_back(item.operation);
  }
  return out;
}

}  // namespace lazycode::schema::config_source_plugin
