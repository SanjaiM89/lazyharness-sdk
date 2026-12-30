#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <set>
#include <string>
#include <vector>

#include "schema/database_migrations.hpp"

using namespace lazycode::schema::database_migrations;

TEST_CASE("database migrations preserve declarative order and flags", "[database-migrations]") {
  const auto &migrations = all();
  REQUIRE(migrations.size() == 72);

  std::set<std::string> seen;
  std::string previous;
  for (const auto &migration : migrations) {
    REQUIRE_FALSE(migration.id.empty());
    REQUIRE_FALSE(migration.statements.empty());
    REQUIRE(seen.insert(migration.id).second);
    if (!previous.empty()) REQUIRE(previous < migration.id);
    previous = migration.id;
  }

  REQUIRE(migrations.front().id == "20260127222353_familiar_lady_ursula");
  REQUIRE(migrations.back().id == "20261220221803_clear_env_secret");

  std::vector<std::string> withoutForeignKeys;
  for (const auto &migration : migrations) {
    if (!migration.foreignKeys) withoutForeignKeys.push_back(migration.id);
  }
  REQUIRE(withoutForeignKeys ==
          std::vector<std::string>{
              "20260604172448_event_sourced_session_input",
              "20260612174303_project_dir_strategy",
              "20260823191254_nullable_workspace_binding",
          });

  REQUIRE(ids().size() == migrations.size());
  REQUIRE(ids().front() == migrations.front().id);
}

TEST_CASE("database migrations keep literal SQL statements and id lookup", "[database-migrations]") {
  const Migration *commands = find("20260211171708_add_project_commands");
  REQUIRE(commands != nullptr);
  REQUIRE(commands->foreignKeys);
  REQUIRE(commands->statements ==
          std::vector<std::string>{"ALTER TABLE `project` ADD `commands` text;"});

  const Migration *initial = find("20260127222353_familiar_lady_ursula");
  REQUIRE(initial != nullptr);
  REQUIRE(initial->statements.size() == 13);
  REQUIRE(initial->statements.front().find("CREATE TABLE `project`") != std::string::npos);
  REQUIRE(initial->statements.back() == "CREATE INDEX `todo_session_idx` ON `todo` (`session_id`);");

  const Migration *clearSecret = find("20261220221803_clear_env_secret");
  REQUIRE(clearSecret != nullptr);
  REQUIRE(clearSecret->statements == std::vector<std::string>{"DELETE FROM `env_secret`;"});

  const Migration *automation = find("20261116043204_automation");
  REQUIRE(automation != nullptr);
  REQUIRE(automation->statements.size() == 8);
  REQUIRE(automation->statements[7] == "DROP TABLE `schedule`;");

  REQUIRE(find("20260410174513_workspace-name") == nullptr);
  REQUIRE(find("20261202041631_blob_hash") == nullptr);
  REQUIRE(find("missing") == nullptr);
}
