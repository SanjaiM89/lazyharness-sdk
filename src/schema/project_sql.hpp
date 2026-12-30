#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "schema/database_tables.hpp"
#include "schema/project.hpp"

namespace lazycode::schema::project::sql {

// The SQLite LIKE pattern used by the visibleProject query predicate.
inline constexpr std::string_view visibleProjectPattern = "scratch-%";

// True when a project row is user-managed. SQLite's default LIKE compares
// ASCII letters case-insensitively, so `scratch-` prefixes are hidden in any
// ASCII casing.
bool isVisibleProject(std::string_view id);

struct UpsertProjectInput {
  project::ID id;
  project::AbsolutePath canonical;
  std::optional<project::Vcs> vcs;
};

// The subset of a project row the upsert statement reads and writes.
struct ProjectRow {
  project::ID id;
  project::AbsolutePath worktree;
  std::optional<std::string> vcs;
  std::vector<project::AbsolutePath> sandboxes;
};

struct UpsertProjectResult {
  bool inserted = false;
  bool updated = false;
};

// Models the insert ... on conflict(id) do update statement. A new project is
// inserted with its canonical worktree, optional VCS name and empty sandboxes.
// On conflict only the VCS column can change: a provided VCS updates when the
// stored value is missing or different, and an absent VCS clears a previously
// stored value. The existing worktree and sandboxes stay untouched.
UpsertProjectResult upsertProject(std::map<project::ID, ProjectRow> &rows,
                                  const UpsertProjectInput &project);

}  // namespace lazycode::schema::project::sql
