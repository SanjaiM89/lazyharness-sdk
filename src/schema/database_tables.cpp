#include "schema/database_tables.hpp"

#include <utility>

namespace lazycode::schema::database {

namespace {

Column text(std::string name) {
  Column column;
  column.name = std::move(name);
  column.type = ColumnType::text;
  return column;
}

Column integer(std::string name) {
  Column column;
  column.name = std::move(name);
  column.type = ColumnType::integer;
  return column;
}

Column real(std::string name) {
  Column column;
  column.name = std::move(name);
  column.type = ColumnType::real;
  return column;
}

Column blob(std::string name) {
  Column column;
  column.name = std::move(name);
  column.type = ColumnType::blob;
  return column;
}

Column pk(Column column) {
  column.primary = true;
  return column;
}

Column required(Column column) {
  column.notNull = true;
  return column;
}

Column json(Column column) {
  column.json = true;
  return column;
}

Column buffer(Column column) {
  column.binary = true;
  return column;
}

Column fallback(Column column, Json value) {
  column.defaultValue = std::move(value);
  return column;
}

Column now(Column column) {
  column.defaultNow = true;
  return column;
}

Column ref(Column column, std::string target, std::string onDelete = {}) {
  column.references = std::move(target);
  column.onDelete = std::move(onDelete);
  return column;
}

Index index(std::string name, std::vector<std::string> columns, bool unique = false, std::string where = {}) {
  return Index{std::move(name), std::move(columns), unique, std::move(where)};
}

std::vector<Column> withTimestamps(std::vector<Column> columns) {
  columns.push_back(timeCreated());
  columns.push_back(timeUpdated());
  return columns;
}

}  // namespace

const Column &timeCreated() {
  static const Column column = [] {
    Column value = integer("time_created");
    value = required(value);
    value = now(value);
    return value;
  }();
  return column;
}

const Column &timeUpdated() {
  static const Column column = [] {
    Column value = integer("time_updated");
    value = required(value);
    value = now(value);
    return value;
  }();
  return column;
}

const Table &kv() {
  static const Table table{
      "kv",
      {pk(text("key")), required(json(text("value"))), timeCreated(), timeUpdated()},
      {},
      {},
  };
  return table;
}

const Table &workspace() {
  static const Table table{
      "workspace",
      {
          pk(text("id")),
          required(text("provider")),
          json(text("binding")),
          required(integer("created_at")),
          required(integer("last_used_at")),
      },
      {},
      {},
  };
  return table;
}

const Table &machine() {
  static const Table table{
      "machine",
      {pk(text("id")), text("key"), required(integer("time_created"))},
      {},
      {index("machine_key_idx", {"key"}, true)},
  };
  return table;
}

const Table &credential() {
  static const Table table{
      "credential",
      withTimestamps({
          pk(text("id")),
          text("integration_id"),
          required(text("label")),
          required(json(text("value"))),
          text("connector_id"),
          text("method_id"),
          integer("active"),
      }),
      {},
      {},
  };
  return table;
}

const Table &permission() {
  static const Table table{
      "permission",
      withTimestamps({
          pk(text("id")),
          required(ref(text("project_id"), "project.id", "cascade")),
          required(text("action")),
          required(text("resource")),
      }),
      {},
      {index("permission_project_action_resource_idx", {"project_id", "action", "resource"}, true)},
  };
  return table;
}

const Table &envSecret() {
  static const Table table{
      "env_secret",
      withTimestamps({
          pk(text("id")),
          required(text("name")),
          required(text("scope")),
          required(text("scope_key")),
          ref(text("project_id"), "project.id", "cascade"),
          required(text("value")),
      }),
      {},
      {index("env_secret_scope_key_name_idx", {"scope_key", "name"}, true)},
  };
  return table;
}

const Table &eventSequence() {
  static const Table table{
      "event_sequence",
      {required(pk(text("aggregate_id"))), required(integer("seq")), text("owner_id")},
      {},
      {},
  };
  return table;
}

const Table &event() {
  static const Table table{
      "event",
      {
          pk(text("id")),
          required(ref(text("aggregate_id"), "event_sequence.aggregate_id", "cascade")),
          required(integer("seq")),
          fallback(required(integer("created")), 0),
          required(text("type")),
          required(json(text("data"))),
      },
      {},
      {
          index("event_aggregate_seq_idx", {"aggregate_id", "seq"}, true),
          index("event_aggregate_type_seq_idx", {"aggregate_id", "type", "seq"}),
      },
  };
  return table;
}

const Table &job() {
  static const Table table{
      "job",
      withTimestamps({
          pk(text("notification_id")),
          required(text("id")),
          required(text("session_id")),
          text("child_session_id"),
          required(text("kind")),
          text("title"),
          required(text("status")),
          text("output"),
          text("error"),
          required(json(text("recovery"))),
      }),
      {},
      {
          index("job_session_idx", {"session_id"}),
          index("job_child_session_idx", {"child_session_id"}),
          index("job_id_idx", {"id"}),
      },
  };
  return table;
}

const Table &account() {
  static const Table table{
      "account",
      withTimestamps({
          pk(text("id")),
          required(text("email")),
          required(text("url")),
          required(text("access_token")),
          required(text("refresh_token")),
          integer("token_expiry"),
      }),
      {},
      {},
  };
  return table;
}

const Table &accountState() {
  static const Table table{
      "account_state",
      {pk(integer("id")), ref(text("active_account_id"), "account.id", "set null"), text("active_org_id")},
      {},
      {},
  };
  return table;
}

const Table &controlAccount() {
  static const Table table{
      "control_account",
      withTimestamps({
          required(text("email")),
          required(text("url")),
          required(text("access_token")),
          required(text("refresh_token")),
          integer("token_expiry"),
          fallback(required(integer("active")), false),
      }),
      {"email", "url"},
      {},
  };
  return table;
}

const Table &space() {
  static const Table table{
      "space",
      {
          required(text("space")),
          required(text("key")),
          text("value"),
          required(integer("revision")),
      },
      {"space", "key"},
      {
          index("space_revision_idx", {"space", "revision"}),
          index("space_live_idx", {"space", "revision"}, false, "value is not null"),
          index("space_tombstone_idx", {"space", "revision", "value"}, false, "value is null"),
      },
  };
  return table;
}

const Table &blobV2() {
  static const Table table{
      "blob_v2",
      withTimestamps({
          pk(text("id")),
          text("session_id"),
          required(text("hash")),
          required(text("mime")),
          required(integer("bytes")),
          text("name"),
          integer("width"),
          integer("height"),
          integer("duration_ms"),
          json(text("metadata")),
      }),
      {},
      {
          index("blob_v2_hash_idx", {"hash"}),
          index("blob_v2_session_hash_idx", {"session_id", "hash"}),
          index("blob_v2_session_idx", {"session_id", "time_created"}, false, "session_id is not null"),
      },
  };
  return table;
}

const Table &artifact() {
  static const Table table{
      "artifact",
      withTimestamps({
          pk(text("id")),
          required(text("project_id")),
          text("session_id"),
          required(text("directory")),
          required(text("provider")),
          required(text("title")),
          required(text("entry")),
          required(text("url")),
          text("visibility"),
          text("destination"),
          fallback(required(json(text("manifest"))), Json{{"spa", false}, {"bindings", Json::array()}, {"crons", Json::array()}}),
          json(text("receipt")),
      }),
      {},
      {
          index("artifact_project_idx", {"project_id", "time_updated"}),
          index("artifact_session_idx", {"session_id"}),
      },
  };
  return table;
}

const Table &automation() {
  static const Table table{
      "automation",
      withTimestamps({
          pk(text("id")),
          required(text("project_id")),
          text("session_id"),
          required(text("directory")),
          required(text("name")),
          required(json(text("trigger"))),
          required(text("tz")),
          required(json(text("action"))),
          fallback(required(text("status")), "active"),
          integer("next_due_at"),
          integer("expires_at"),
          fallback(required(integer("run_count")), 0),
          fallback(required(integer("failures")), 0),
          integer("last_run_at"),
          text("last_message_id"),
          text("last_outcome"),
          text("last_output"),
          text("timeout"),
          integer("retry_at"),
          json(text("state")),
          json(text("event_position")),
      }),
      {},
      {
          index("automation_project_idx", {"project_id"}),
          index("automation_session_idx", {"session_id"}),
          index("automation_active_idx", {"next_due_at"}, false, "status = 'active'"),
      },
  };
  return table;
}

const Table &worktree() {
  static const Table table{
      "worktree",
      {
          required(ref(text("project_id"), "project.id", "cascade")),
          required(text("directory")),
          text("strategy"),
          now(required(integer("time_created"))),
      },
      {"project_id", "directory"},
      {},
  };
  return table;
}

const Table &project() {
  static const Table table{
      "project",
      {
          pk(text("id")),
          required(text("worktree")),
          text("vcs"),
          text("name"),
          text("icon_url"),
          text("icon_url_override"),
          text("icon_color"),
          timeCreated(),
          timeUpdated(),
          integer("time_initialized"),
          now(fallback(required(integer("time_active")), 0)),
          integer("time_archived"),
          required(text("sandboxes")),
          json(text("commands")),
      },
      {},
      {},
  };
  return table;
}

const Table &projectDirectory() {
  static const Table table{
      "project_directory",
      {
          required(ref(text("project_id"), "project.id", "cascade")),
          required(text("directory")),
          text("type"),
          text("strategy"),
          now(required(integer("time_created"))),
      },
      {"project_id", "directory"},
      {},
  };
  return table;
}

const Table &codeModeReplSession() {
  static const Table table{
      "codemode_repl_session",
      {
          ref(pk(text("session_id")), "session_v2.id", "cascade"),
          required(integer("visible_seq")),
          required(buffer(blob("root_blob"))),
          required(integer("bytes")),
          json(text("metadata")),
          required(integer("time_updated")),
      },
      {},
      {},
  };
  return table;
}

const Table &codeModeReplBlob() {
  static const Table table{
      "codemode_repl_blob",
      {pk(text("hash")), required(integer("bytes")), required(buffer(blob("data")))},
      {},
      {},
  };
  return table;
}

const Table &codeModeReplBlobRef() {
  static const Table table{
      "codemode_repl_blob_ref",
      {required(ref(text("session_id"), "session_v2.id", "cascade")), required(text("hash"))},
      {"session_id", "hash"},
      {index("codemode_repl_blob_ref_hash_idx", {"hash"})},
  };
  return table;
}

const Table &sessionV2() {
  static const Table table{
      "session_v2",
      withTimestamps({
          pk(text("id")),
          required(ref(text("project_id"), "project.id", "cascade")),
          text("workspace_id"),
          text("parent_id"),
          text("fork_session_id"),
          json(text("fork_boundary")),
          required(text("slug")),
          required(text("directory")),
          text("path"),
          text("title"),
          required(text("version")),
          text("share_url"),
          integer("summary_additions"),
          integer("summary_deletions"),
          integer("summary_files"),
          json(text("summary_diffs")),
          json(text("metadata")),
          fallback(required(real("cost")), 0),
          fallback(required(integer("tokens_input")), 0),
          fallback(required(integer("tokens_output")), 0),
          fallback(required(integer("tokens_reasoning")), 0),
          fallback(required(integer("tokens_cache_read")), 0),
          fallback(required(integer("tokens_cache_write")), 0),
          json(text("revert")),
          json(text("permission")),
          text("agent"),
          json(text("model")),
          integer("time_busy"),
          integer("time_idle"),
          integer("time_viewed"),
          text("idle_outcome"),
          integer("time_compacting"),
          integer("time_archived"),
          integer("time_suspended"),
          fallback(required(integer("resume_attempts")), 0),
          fallback(required(integer("doorbell")), false),
      }),
      {},
      {
          index("session_v2_project_idx", {"project_id"}),
          index("session_v2_workspace_idx", {"workspace_id"}),
          index("session_v2_parent_time_updated_idx", {"parent_id", "time_updated"}),
          index("session_v2_time_suspended_idx", {"time_suspended"}, false, "time_suspended is not null"),
          index("session_v2_doorbell_idx", {"id"}, false, "doorbell = 1"),
      },
  };
  return table;
}

const Table &sessionMessage() {
  static const Table table{
      "session_message",
      withTimestamps({
          pk(text("id")),
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(text("type")),
          required(integer("seq")),
          required(json(text("data"))),
      }),
      {},
      {
          index("session_message_session_seq_idx", {"session_id", "seq"}, true),
          index("session_message_session_type_seq_idx", {"session_id", "type", "seq"}),
          index("session_message_session_time_created_id_idx", {"session_id", "time_created", "id"}),
          index("session_message_time_created_idx", {"time_created"}),
      },
  };
  return table;
}

const Table &sessionPart() {
  static const Table table{
      "session_part",
      withTimestamps({
          required(ref(text("message_id"), "session_message.id", "cascade")),
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(integer("ordinal")),
          required(text("type")),
          text("call_id"),
          required(json(text("data"))),
      }),
      {"message_id", "ordinal"},
      {index("session_part_session_message_idx", {"session_id", "message_id", "ordinal"})},
  };
  return table;
}

const Table &sessionInbox() {
  static const Table table{
      "session_inbox",
      {
          pk(text("id")),
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(text("type")),
          required(json(text("payload"))),
          required(text("delivery")),
          fallback(required(integer("wake_on_restart")), false),
          required(integer("enqueued_seq")),
          now(required(integer("time_created"))),
      },
      {},
      {
          index("session_inbox_session_delivery_seq_idx", {"session_id", "delivery", "enqueued_seq"}),
          index("session_inbox_session_enqueued_seq_idx", {"session_id", "enqueued_seq"}, true),
      },
  };
  return table;
}

const Table &instructionEntry() {
  static const Table table{
      "instruction_entry",
      withTimestamps({
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(text("key")),
          json(text("value")),
          fallback(required(integer("removed")), false),
      }),
      {"session_id", "key"},
      {},
  };
  return table;
}

const Table &instructionBlob() {
  static const Table table{
      "instruction_blob",
      {pk(text("hash")), json(text("value"))},
      {},
      {},
  };
  return table;
}

const Table &instructionState() {
  static const Table table{
      "instruction_state",
      {
          ref(pk(text("session_id")), "session_v2.id", "cascade"),
          required(integer("epoch_start")),
          required(integer("through_seq")),
          required(json(text("initial_values"))),
          required(json(text("current_values"))),
      },
      {},
      {},
  };
  return table;
}

const Table &legacyBlob() {
  static const Table table{
      "blob",
      {
          pk(text("hash")),
          required(text("mime")),
          required(integer("bytes")),
          integer("width"),
          integer("height"),
          required(buffer(blob("data"))),
          now(required(integer("time_created"))),
      },
      {},
      {},
  };
  return table;
}

const Table &legacyBlobRef() {
  static const Table table{
      "blob_ref",
      {
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(text("message_id")),
          required(ref(text("hash"), "blob.hash", "cascade")),
          required(integer("seq")),
      },
      {"session_id", "message_id", "hash"},
      {
          index("blob_ref_hash_idx", {"hash"}),
          index("blob_ref_session_seq_idx", {"session_id", "seq"}),
      },
  };
  return table;
}

const Table &blobRef() {
  static const Table table{
      "blob_ref_v2",
      {
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(text("message_id")),
          required(ref(text("blob_id"), "blob_v2.id", "cascade")),
          required(integer("seq")),
      },
      {"session_id", "message_id", "blob_id"},
      {
          index("blob_ref_v2_blob_idx", {"blob_id"}),
          index("blob_ref_v2_session_seq_idx", {"session_id", "seq"}),
      },
  };
  return table;
}

const Table &sessionAsset() {
  static const Table table{
      "session_asset",
      withTimestamps({
          pk(text("id")),
          required(ref(text("session_id"), "session_v2.id", "cascade")),
          required(text("message_id")),
          required(integer("seq")),
          required(integer("position")),
          text("call_id"),
          required(text("source")),
          required(text("type")),
          required(text("mime")),
          text("name"),
          required(text("key")),
          ref(text("blob_id"), "blob_v2.id", "set null"),
          text("path"),
          text("environment_id"),
          integer("bytes"),
          integer("width"),
          integer("height"),
          integer("duration_ms"),
          text("text"),
      }),
      {},
      {
          index("session_asset_session_seq_idx", {"session_id", "seq", "position"}),
          index("session_asset_session_key_idx", {"session_id", "key"}),
          index("session_asset_blob_idx", {"blob_id"}),
      },
  };
  return table;
}

}  // namespace lazycode::schema::database
