#pragma once

#include <optional>
#include <string>
#include <vector>

namespace lazycode::schema::instruction_discovery {

// One instruction file or configured remote instruction source.
struct File {
  // Absolute file path or configured remote instruction URL.
  std::string path;
  std::string content;

  bool operator==(const File &) const = default;
};

// CLAUDE.md stands in for AGENTS.md in a directory that has none.
std::vector<std::string> filenames(bool claude);

// Renders files in insertion order, separated by one blank line.
std::string render(const std::vector<File> &files);

// Renders granular update text for files that were removed, added, or changed.
// Returns nullopt when the keyed lists have no differences.
std::optional<std::string> renderUpdate(const std::vector<File> &previous,
                                        const std::vector<File> &current);

}  // namespace lazycode::schema::instruction_discovery
