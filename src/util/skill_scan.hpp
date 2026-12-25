#pragma once

#include <string>
#include <vector>

#include "util/fs_util.hpp"

namespace lazycode::util::skill_scan {

constexpr int MAX_DEPTH = 6;

// Directory watch ignore patterns shared with the skill plugin, including the
// default ignored directories, hidden entries and their descendants.
const std::vector<std::string> &ignore();

// Walks directory roots breadth-first up to MAX_DEPTH, treating a directory
// containing SKILL.md as one skill and not descending into it or listing its
// other markdown files. Only a root's own markdown files are listed.
std::vector<std::string> scan(const std::string &root, const fs_util::Service &fs);
std::vector<std::string> scan(const std::string &root);

}  // namespace lazycode::util::skill_scan
