#include "schema/reference_list.hpp"

#include <optional>
#include <type_traits>

#include "util/repository.hpp"

namespace lazycode::schema::reference_list {

void SourceMap::set(const std::string &name, reference::Source source) {
  for (auto &entry : entries_) {
    if (entry.first == name) {
      entry.second = std::move(source);
      return;
    }
  }
  entries_.emplace_back(name, std::move(source));
}

void SourceMap::remove(const std::string &name) {
  for (auto it = entries_.begin(); it != entries_.end(); ++it) {
    if (it->first == name) {
      entries_.erase(it);
      return;
    }
  }
}

const reference::Source *SourceMap::get(const std::string &name) const {
  for (const auto &entry : entries_) {
    if (entry.first == name) return &entry.second;
  }
  return nullptr;
}

namespace {

std::optional<std::string> sourceDescription(const reference::Source &source) {
  return std::visit([](const auto &value) { return value.description; }, source);
}

std::optional<bool> sourceHidden(const reference::Source &source) {
  return std::visit([](const auto &value) { return value.hidden; }, source);
}

}  // namespace

std::vector<reference::Info> list(const SourceMap &sources, const std::string &reposRoot) {
  std::vector<reference::Info> out;
  for (const auto &[name, source] : sources.entries()) {
    reference::Info info;
    info.name = name;
    info.description = sourceDescription(source);
    info.hidden = sourceHidden(source);
    info.source = source;
    if (const auto *local = std::get_if<reference::LocalSource>(&source)) {
      info.path = local->path;
      out.push_back(std::move(info));
      continue;
    }
    const auto &git = std::get<reference::GitSource>(source);
    const auto repository = util::repository::parse(git.repository);
    if (!repository || !util::repository::isRemote(*repository)) continue;
    std::optional<std::string> branch;
    if (git.branch && !git.branch->empty()) {
      try {
        util::repository::validateBranch(*git.branch);
      } catch (const util::repository::InvalidBranchError &) {
        continue;
      }
      branch = git.branch;
    }
    info.path = util::repository::cachePath(reposRoot, *repository, branch);
    out.push_back(std::move(info));
  }
  return out;
}

}  // namespace lazycode::schema::reference_list
