#include <catch2/catch_test_macros.hpp>

#include "schema/worktree.hpp"

using namespace lazycode::schema;

TEST_CASE("allows the server to choose the destination", "[worktree]") {
  const auto input = decode<worktree::CreateInput>({{"projectID", "project"}});
  REQUIRE(input.hasValue());
  REQUIRE_FALSE(input.value().directory.has_value());
  REQUIRE(encode(input.value()) == Json{{"projectID", "project"}});
}

TEST_CASE("preserves an explicit destination", "[worktree]") {
  const Json value = {{"projectID", "project"}, {"directory", "/custom/worktrees"}};
  const auto input = decode<worktree::CreateInput>(value);
  REQUIRE(input.hasValue());
  REQUIRE(encode(input.value()) == value);
}

TEST_CASE("worktree mutations require a project and configuration owns strategy selection", "[worktree]") {
  const auto value = decode<worktree::CreateInput>({{"projectID", "project"}, {"name", "task"}});
  REQUIRE(value.hasValue());
  REQUIRE(encode(value.value()) == Json{{"projectID", "project"}, {"name", "task"}});
  REQUIRE_FALSE(decode<worktree::CreateInput>(Json::object()).hasValue());
  REQUIRE_FALSE(decode<worktree::RemoveInput>({{"directory", "/repo/task"}, {"force", false}}).hasValue());
}

TEST_CASE("inventory contains only the directory and its owning strategy", "[worktree]") {
  const auto value = decode<worktree::Directory>({{"directory", "/repo/task"}, {"strategy", "git"}});
  REQUIRE(value.hasValue());
  REQUIRE(encode(value.value()) == Json{{"directory", "/repo/task"}, {"strategy", "git"}});
}

TEST_CASE("strategy failures can request force confirmation without Core or Git dependencies", "[worktree]") {
  const auto withForce = decode<worktree::OperationError>({{"message", "Dirty worktree"}, {"forceRequired", true}});
  REQUIRE(withForce.hasValue());
  REQUIRE(withForce.value().forceRequired == true);

  const auto plain = decode<worktree::OperationError>({{"message", "Failed"}});
  REQUIRE(plain.hasValue());
  REQUIRE_FALSE(encode(plain.value()).contains("forceRequired"));
}
