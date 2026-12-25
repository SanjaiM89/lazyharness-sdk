#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <vector>

#include "schema/worktree.hpp"

using namespace lazycode::schema;

namespace {

worktree::ResolvedData resolvedEvent() {
  return worktree::ResolvedData{
      .projectID = "repository",
      .directory = "/repo",
      .previous = "previous",
      .adopted = std::vector<std::string>{"directory-root", "directory-nested"},
  };
}

}  // namespace

TEST_CASE("adopts explicitly superseded directory projects", "[client-worktree]") {
  const auto root = worktree::adopt(
      worktree::SessionPlace{.projectID = "directory-root", .directory = "/repo"}, resolvedEvent());
  REQUIRE(root == std::optional<worktree::Adopted>(worktree::Adopted{"repository", std::nullopt}));

  const auto nested = worktree::adopt(
      worktree::SessionPlace{.projectID = "directory-nested", .directory = "/repo/packages/app"}, resolvedEvent());
  REQUIRE(nested == std::optional<worktree::Adopted>(worktree::Adopted{"repository", "packages/app"}));
}

TEST_CASE("preserves existing previous-project and global adoption", "[client-worktree]") {
  const auto previous = worktree::adopt(
      worktree::SessionPlace{.projectID = "previous", .directory = "/repo/packages/app"}, resolvedEvent());
  REQUIRE(previous == std::optional<worktree::Adopted>(worktree::Adopted{"repository", "packages/app"}));

  const auto global = worktree::adopt(
      worktree::SessionPlace{.projectID = std::string(project_id::Global), .directory = "/repo/packages/app"}, resolvedEvent());
  REQUIRE(global == std::optional<worktree::Adopted>(worktree::Adopted{"repository", "packages/app"}));
}

TEST_CASE("leaves unrelated projects, sibling directories, and workspaces unchanged", "[client-worktree]") {
  REQUIRE_FALSE(worktree::adopt(worktree::SessionPlace{.projectID = "other", .directory = "/repo/vendor"}, resolvedEvent())
                    .has_value());
  REQUIRE_FALSE(worktree::adopt(worktree::SessionPlace{.projectID = std::string(project_id::Global), .directory = "/repo-other"},
                                 resolvedEvent())
                    .has_value());
  REQUIRE_FALSE(worktree::adopt(worktree::SessionPlace{.projectID = "repository", .directory = "/repo"}, resolvedEvent())
                    .has_value());
  REQUIRE_FALSE(worktree::adopt(worktree::SessionPlace{.projectID = "directory-root",
                                                       .directory = "/repo",
                                                       .workspaceID = "remote"},
                                resolvedEvent())
                    .has_value());
}

TEST_CASE("normalizes Windows directory separators", "[client-worktree]") {
  auto windowsEvent = resolvedEvent();
  windowsEvent.directory = "C:\\repo";
  REQUIRE(worktree::adopt(worktree::SessionPlace{.projectID = "directory-nested",
                                                 .directory = "C:\\repo\\packages\\app"},
                          windowsEvent) ==
          std::optional<worktree::Adopted>(worktree::Adopted{"repository", "packages/app"}));
  REQUIRE(worktree::adopt(worktree::SessionPlace{.projectID = "directory-nested",
                                                 .directory = "c:/Repo/packages/App"},
                          windowsEvent) ==
          std::optional<worktree::Adopted>(worktree::Adopted{"repository", "packages/App"}));
}

TEST_CASE("normalizes aliases and rejects paths that leave the repository", "[client-worktree]") {
  REQUIRE(worktree::adopt(worktree::SessionPlace{.projectID = "directory-nested",
                                                 .directory = "/repo/alias/../packages/app"},
                          resolvedEvent()) ==
          std::optional<worktree::Adopted>(worktree::Adopted{"repository", "packages/app"}));
  REQUIRE_FALSE(worktree::adopt(worktree::SessionPlace{.projectID = std::string(project_id::Global), .directory = "/repo/../other"},
                                 resolvedEvent())
                    .has_value());
  auto rootEvent = resolvedEvent();
  rootEvent.directory = "/";
  REQUIRE(worktree::adopt(worktree::SessionPlace{.projectID = std::string(project_id::Global), .directory = "/app"}, rootEvent) ==
          std::optional<worktree::Adopted>(worktree::Adopted{"repository", "app"}));
}

TEST_CASE("decodes existing durable events without adopted project IDs", "[client-worktree]") {
  const Json value = {{"projectID", "repository"}, {"directory", "/repo"}, {"previous", std::string(project_id::Global)}};
  const auto decoded = worktree::events::Resolved().decodeData(value);
  REQUIRE(decoded.hasValue());
  REQUIRE(decoded.value() == value);
  REQUIRE_FALSE(decoded.value().contains("adopted"));
}
