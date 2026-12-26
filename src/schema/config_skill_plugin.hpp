#pragma once

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/config.hpp"
#include "schema/skill.hpp"

namespace lazycode::schema::config_skill_plugin {

inline constexpr std::array<std::string_view, 2> sourceDirectories{".claude", ".agents"};

struct CompatibilityRoots {
  std::vector<std::string> claude;
  std::vector<std::string> agents;

  bool operator==(const CompatibilityRoots &) const = default;
};

// Maps config directory/document entries to deduped skill sources. Directory
// entries contribute `skill` and `skills` subdirectories; document entries
// contribute HTTP(S) URL sources or expanded/relative directory sources.
std::vector<skill::Source> resolve(const std::vector<config::Entry> &entries, const std::string &home,
                                   const std::string &directory);

// Returns the first missing path in the chain from `target` to an existing
// parent, or nothing when no parent exists.
using DirectoryCheck = std::function<bool(const std::string &)>;
std::optional<std::string> firstMissing(const std::string &target, const DirectoryCheck &isDir);

// The `.claude/skills` and `.agents/skills` directories from compatibility roots.
std::vector<std::string> compatibilityDirectories(const CompatibilityRoots &roots);

// Whether a changed path belongs to `.claude`/`.agents` or one of the roots.
bool isCompatibilitySource(const CompatibilityRoots &roots, const std::string &file);

struct LoadResult {
  std::vector<skill::Info> skills;
  bool complete = true;

  bool operator==(const LoadResult &) const = default;
};

using Pull = std::function<std::optional<std::vector<std::string>>(const std::string &url)>;
using Scan = std::function<std::vector<std::string>(const std::string &directory)>;
using ReadFile = std::function<std::optional<std::string>(const std::string &filepath)>;

// Loads all skill files from one source. URL pulls returning nothing or
// failing yield no directories and mark the result incomplete. Unreadable,
// empty and skipped markdown files are ignored. Defaults use the filesystem
// skill scanner and safe file reader when callbacks are omitted.
LoadResult load(const skill::Source &source, const Pull &pull = {}, const Scan &scan = {},
                const ReadFile &readFile = {});

// Loads sources in order, keeping the first-seen order of skill ids while
// later sources replace the skill for the same id. Completeness is the AND of
// every source load.
LoadResult loadAll(const std::vector<skill::Source> &sources, const Pull &pull = {}, const Scan &scan = {},
                   const ReadFile &readFile = {});

}  // namespace lazycode::schema::config_skill_plugin
