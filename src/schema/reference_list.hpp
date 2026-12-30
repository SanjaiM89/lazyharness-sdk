#pragma once

#include <string>
#include <utility>
#include <vector>

#include "schema/reference.hpp"

namespace lazycode::schema::reference_list {

// Insertion-ordered reference sources mirroring JavaScript Map behavior:
// setting an existing name replaces its value in place.
class SourceMap {
 public:
  void set(const std::string &name, reference::Source source);
  void remove(const std::string &name);
  [[nodiscard]] const reference::Source *get(const std::string &name) const;
  [[nodiscard]] const std::vector<std::pair<std::string, reference::Source>> &entries() const { return entries_; }

 private:
  std::vector<std::pair<std::string, reference::Source>> entries_;
};

// Lists references in source insertion order: local sources always appear;
// git sources whose repository cannot be parsed as a remote or whose branch is
// invalid are skipped. Git paths resolve into the repository cache under
// `reposRoot`.
std::vector<reference::Info> list(const SourceMap &sources, const std::string &reposRoot);

}  // namespace lazycode::schema::reference_list
