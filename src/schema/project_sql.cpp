#include "schema/project_sql.hpp"

#include <utility>

namespace lazycode::schema::project::sql {
namespace {

char asciiLower(char value) {
  return value >= 'A' && value <= 'Z' ? static_cast<char>(value - 'A' + 'a') : value;
}

}  // namespace

bool isVisibleProject(std::string_view id) {
  constexpr std::string_view prefix = "scratch-";
  if (id.size() < prefix.size()) return true;
  for (std::size_t index = 0; index < prefix.size(); index++) {
    if (asciiLower(id[index]) != prefix[index]) return true;
  }
  return false;
}

UpsertProjectResult upsertProject(std::map<project::ID, ProjectRow> &rows,
                                  const UpsertProjectInput &project) {
  const auto existing = rows.find(project.id);
  if (existing == rows.end()) {
    ProjectRow row;
    row.id = project.id;
    row.worktree = project.canonical;
    if (project.vcs.has_value()) row.vcs = project.vcs->type;
    rows.emplace(project.id, std::move(row));
    return UpsertProjectResult{true, false};
  }

  ProjectRow &row = existing->second;
  if (project.vcs.has_value()) {
    if (!row.vcs.has_value() || *row.vcs != project.vcs->type) {
      row.vcs = project.vcs->type;
      return UpsertProjectResult{false, true};
    }
    return UpsertProjectResult{false, false};
  }

  if (row.vcs.has_value()) {
    row.vcs.reset();
    return UpsertProjectResult{false, true};
  }
  return UpsertProjectResult{false, false};
}

}  // namespace lazycode::schema::project::sql
