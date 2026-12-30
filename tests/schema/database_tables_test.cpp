#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

#include "schema/database_tables.hpp"

namespace {

using lazycode::schema::Json;
using namespace lazycode::schema::database;

const Column *column(const Table &table, const std::string &name) {
  auto found = std::find_if(table.columns.begin(), table.columns.end(),
                            [&](const Column &item) { return item.name == name; });
  return found == table.columns.end() ? nullptr : &*found;
}

bool hasIndex(const Table &table, const std::string &name) {
  return std::any_of(table.indices.begin(), table.indices.end(),
                     [&](const Index &index) { return index.name == name; });
}

}  // namespace

TEST_CASE("shared timestamp columns default to the wall clock", "[schema][database-tables]") {
  CHECK(timeCreated().name == "time_created");
  CHECK(timeCreated().type == ColumnType::integer);
  CHECK(timeCreated().notNull);
  CHECK(timeCreated().defaultNow);
  CHECK(timeUpdated().name == "time_updated");
  CHECK(timeUpdated().type == ColumnType::integer);
  CHECK(timeUpdated().notNull);
  CHECK(timeUpdated().defaultNow);
}

TEST_CASE("KV and workspace tables keep their declared columns", "[schema][database-tables]") {
  const auto &kvTable = kv();
  CHECK(kvTable.name == "kv");
  REQUIRE(column(kvTable, "key") != nullptr);
  CHECK(column(kvTable, "key")->primary);
  REQUIRE(column(kvTable, "value") != nullptr);
  CHECK(column(kvTable, "value")->notNull);
  CHECK(column(kvTable, "value")->json);
  CHECK(column(kvTable, "time_created") != nullptr);
  CHECK(column(kvTable, "time_updated") != nullptr);

  const auto &ws = workspace();
  CHECK(ws.name == "workspace");
  CHECK(column(ws, "provider")->notNull);
  CHECK(column(ws, "binding")->json);
  CHECK(column(ws, "created_at")->notNull);
  CHECK(column(ws, "last_used_at")->notNull);
}

TEST_CASE("indexes and references match the SQLite schema", "[schema][database-tables]") {
  const auto &machines = machine();
  CHECK(hasIndex(machines, "machine_key_idx"));
  const auto keyIndex = std::find_if(machines.indices.begin(), machines.indices.end(),
                                     [](const Index &index) { return index.name == "machine_key_idx"; });
  CHECK(keyIndex->unique);
  CHECK(keyIndex->columns == std::vector<std::string>{"key"});

  const auto &permissions = permission();
  REQUIRE(column(permissions, "project_id") != nullptr);
  CHECK(column(permissions, "project_id")->references == "project.id");
  CHECK(column(permissions, "project_id")->onDelete == "cascade");

  const auto &events = event();
  CHECK(hasIndex(events, "event_aggregate_seq_idx"));
  CHECK(column(events, "created")->defaultValue == std::optional<Json>(0));

  const auto &sessions = sessionV2();
  CHECK(hasIndex(sessions, "session_v2_time_suspended_idx"));
  CHECK(hasIndex(sessions, "session_v2_doorbell_idx"));
  CHECK(column(sessions, "cost")->type == ColumnType::real);
  CHECK(column(sessions, "cost")->defaultValue == std::optional<Json>(0));
  CHECK(column(sessions, "doorbell")->defaultValue == std::optional<Json>(false));
}

TEST_CASE("model, portability and session tables match the SQLite schema", "[schema][database-tables]") {
  CHECK(accountState().name == "account_state");
  CHECK(column(accountState(), "active_account_id")->onDelete == "set null");
  CHECK(controlAccount().primaryKey == std::vector<std::string>{"email", "url"});
  CHECK(space().primaryKey == std::vector<std::string>{"space", "key"});
  CHECK(hasIndex(space(), "space_live_idx"));
  CHECK(blobV2().name == "blob_v2");
  CHECK(column(blobV2(), "metadata")->json);
  CHECK(column(artifact(), "manifest")->defaultValue.has_value());
  CHECK(column(automation(), "status")->defaultValue == std::optional<Json>("active"));
  CHECK(column(worktree(), "time_created")->defaultNow);
  CHECK(worktree().primaryKey == std::vector<std::string>{"project_id", "directory"});

  CHECK(codeModeReplSession().name == "codemode_repl_session");
  CHECK(column(codeModeReplSession(), "root_blob")->type == ColumnType::blob);
  CHECK(column(codeModeReplSession(), "root_blob")->binary);
  CHECK(codeModeReplBlob().primaryKey.empty());
  CHECK(column(codeModeReplBlob(), "hash")->primary);
  CHECK(codeModeReplBlobRef().primaryKey == std::vector<std::string>{"session_id", "hash"});
  CHECK(hasIndex(codeModeReplBlobRef(), "codemode_repl_blob_ref_hash_idx"));

  CHECK(sessionMessage().name == "session_message");
  CHECK(column(sessionMessage(), "data")->json);
  CHECK(sessionPart().primaryKey == std::vector<std::string>{"message_id", "ordinal"});
  CHECK(column(sessionInbox(), "wake_on_restart")->defaultValue == std::optional<Json>(false));
  CHECK(instructionEntry().primaryKey == std::vector<std::string>{"session_id", "key"});
  CHECK(column(instructionState(), "initial_values")->notNull);
  CHECK(column(legacyBlob(), "data")->type == ColumnType::blob);
  CHECK(legacyBlobRef().primaryKey == std::vector<std::string>{"session_id", "message_id", "hash"});
  CHECK(blobRef().name == "blob_ref_v2");
  CHECK(sessionAsset().name == "session_asset");
  CHECK(column(sessionAsset(), "blob_id")->onDelete == "set null");
}
