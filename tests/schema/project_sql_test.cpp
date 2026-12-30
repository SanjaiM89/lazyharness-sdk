#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "schema/project_sql.hpp"

namespace {

using lazycode::schema::Json;
using namespace lazycode::schema::database;
using namespace lazycode::schema::project;
using namespace lazycode::schema::project::sql;

const Column *column(const Table &table, const std::string &name) {
  auto found = std::find_if(table.columns.begin(), table.columns.end(),
                            [&](const Column &item) { return item.name == name; });
  return found == table.columns.end() ? nullptr : &*found;
}

}  // namespace

TEST_CASE("project and project directory tables match the SQLite schema",
          "[schema][project-sql]") {
  const Table &projects = project();
  CHECK(projects.name == "project");
  REQUIRE(column(projects, "id") != nullptr);
  CHECK(column(projects, "id")->primary);
  REQUIRE(column(projects, "worktree") != nullptr);
  CHECK(column(projects, "worktree")->notNull);
  REQUIRE(column(projects, "vcs") != nullptr);
  CHECK_FALSE(column(projects, "vcs")->notNull);
  CHECK(column(projects, "name") != nullptr);
  CHECK(column(projects, "icon_url") != nullptr);
  CHECK(column(projects, "icon_url_override") != nullptr);
  CHECK(column(projects, "icon_color") != nullptr);
  REQUIRE(column(projects, "time_created") != nullptr);
  CHECK(column(projects, "time_created")->defaultNow);
  CHECK(column(projects, "time_updated") != nullptr);
  CHECK(column(projects, "time_updated")->defaultNow);
  CHECK(column(projects, "time_initialized") != nullptr);
  REQUIRE(column(projects, "time_active") != nullptr);
  CHECK(column(projects, "time_active")->notNull);
  CHECK(column(projects, "time_active")->defaultValue == std::optional<Json>(0));
  CHECK(column(projects, "time_active")->defaultNow);
  CHECK(column(projects, "time_archived") != nullptr);
  REQUIRE(column(projects, "sandboxes") != nullptr);
  CHECK(column(projects, "sandboxes")->notNull);
  CHECK_FALSE(column(projects, "sandboxes")->json);
  REQUIRE(column(projects, "commands") != nullptr);
  CHECK(column(projects, "commands")->json);
  CHECK(projects.primaryKey.empty());

  const Table &directories = projectDirectory();
  CHECK(directories.name == "project_directory");
  REQUIRE(column(directories, "project_id") != nullptr);
  CHECK(column(directories, "project_id")->notNull);
  CHECK(column(directories, "project_id")->references == "project.id");
  CHECK(column(directories, "project_id")->onDelete == "cascade");
  REQUIRE(column(directories, "directory") != nullptr);
  CHECK(column(directories, "directory")->notNull);
  CHECK(column(directories, "type") != nullptr);
  CHECK(column(directories, "strategy") != nullptr);
  REQUIRE(column(directories, "time_created") != nullptr);
  CHECK(column(directories, "time_created")->notNull);
  CHECK(column(directories, "time_created")->defaultNow);
  CHECK(directories.primaryKey == std::vector<std::string>{"project_id", "directory"});
}

TEST_CASE("visible project filter hides scratch folders like SQLite LIKE",
          "[schema][project-sql]") {
  CHECK(visibleProjectPattern == "scratch-%");
  CHECK_FALSE(isVisibleProject("scratch-abc123"));
  CHECK_FALSE(isVisibleProject("SCRATCH-ABC123"));
  CHECK_FALSE(isVisibleProject("Scratch-"));
  CHECK(isVisibleProject("scratch"));
  CHECK(isVisibleProject("scratch"));
  CHECK(isVisibleProject("scratchx-abc"));
  CHECK(isVisibleProject("project"));
  CHECK(isVisibleProject(""));
  CHECK(isVisibleProject("my-scratch-abc"));
}

TEST_CASE("project upsert inserts canonical worktree and optional VCS",
          "[schema][project-sql]") {
  std::map<ID, ProjectRow> rows;

  const UpsertProjectResult created =
      upsertProject(rows, UpsertProjectInput{"proj_1", "/work/project", Vcs{"git", "/work/project/.git"}});
  CHECK(created.inserted);
  CHECK_FALSE(created.updated);
  REQUIRE(rows.contains("proj_1"));
  CHECK(rows.at("proj_1").id == "proj_1");
  CHECK(rows.at("proj_1").worktree == "/work/project");
  CHECK(rows.at("proj_1").vcs == std::optional<std::string>("git"));
  CHECK(rows.at("proj_1").sandboxes.empty());

  const UpsertProjectResult second =
      upsertProject(rows, UpsertProjectInput{"proj_2", "/work/two", std::nullopt});
  CHECK(second.inserted);
  CHECK_FALSE(second.updated);
  REQUIRE(rows.contains("proj_2"));
  CHECK(rows.at("proj_2").worktree == "/work/two");
  CHECK_FALSE(rows.at("proj_2").vcs.has_value());
}

TEST_CASE("project upsert updates only VCS when the stored value changes",
          "[schema][project-sql]") {
  std::map<ID, ProjectRow> rows;
  ProjectRow existing;
  existing.id = "proj_1";
  existing.worktree = "/original";
  existing.vcs = "git";
  existing.sandboxes = {"/original/sandbox"};
  rows.emplace(existing.id, existing);

  const UpsertProjectResult unchanged =
      upsertProject(rows, UpsertProjectInput{"proj_1", "/ignored", Vcs{"git", "/store"}});
  CHECK_FALSE(unchanged.inserted);
  CHECK_FALSE(unchanged.updated);
  CHECK(rows.at("proj_1").worktree == "/original");
  CHECK(rows.at("proj_1").vcs == std::optional<std::string>("git"));
  CHECK(rows.at("proj_1").sandboxes == std::vector<AbsolutePath>{"/original/sandbox"});

  const UpsertProjectResult changed =
      upsertProject(rows, UpsertProjectInput{"proj_1", "/ignored", Vcs{"hg", "/store"}});
  CHECK_FALSE(changed.inserted);
  CHECK(changed.updated);
  CHECK(rows.at("proj_1").worktree == "/original");
  CHECK(rows.at("proj_1").vcs == std::optional<std::string>("hg"));
  CHECK(rows.at("proj_1").sandboxes == std::vector<AbsolutePath>{"/original/sandbox"});

  const UpsertProjectResult cleared =
      upsertProject(rows, UpsertProjectInput{"proj_1", "/ignored", std::nullopt});
  CHECK_FALSE(cleared.inserted);
  CHECK(cleared.updated);
  CHECK_FALSE(rows.at("proj_1").vcs.has_value());
  CHECK(rows.at("proj_1").worktree == "/original");

  const UpsertProjectResult alreadyClear =
      upsertProject(rows, UpsertProjectInput{"proj_1", "/ignored", std::nullopt});
  CHECK_FALSE(alreadyClear.inserted);
  CHECK_FALSE(alreadyClear.updated);
  CHECK_FALSE(rows.at("proj_1").vcs.has_value());

  const UpsertProjectResult setFromNull =
      upsertProject(rows, UpsertProjectInput{"proj_1", "/ignored", Vcs{"git", "/store"}});
  CHECK_FALSE(setFromNull.inserted);
  CHECK(setFromNull.updated);
  CHECK(rows.at("proj_1").vcs == std::optional<std::string>("git"));
}
