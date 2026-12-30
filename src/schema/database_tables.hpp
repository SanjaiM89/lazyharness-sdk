#pragma once

#include <optional>
#include <string>
#include <vector>

#include "schema/codec.hpp"

namespace lazycode::schema::database {

// Portable descriptions of the Drizzle SQLite table declarations. The
// database runtime executes SQL; these descriptors keep table, column,
// default, reference and index metadata in one testable place.

enum class ColumnType { text, integer, real, blob };

struct Column {
  std::string name;
  ColumnType type = ColumnType::text;
  bool primary = false;
  bool notNull = false;
  bool json = false;
  bool binary = false;
  std::optional<Json> defaultValue;
  bool defaultNow = false;
  std::string references;
  std::string onDelete;

  bool operator==(const Column &) const = default;
};

struct Index {
  std::string name;
  std::vector<std::string> columns;
  bool unique = false;
  std::string where;

  bool operator==(const Index &) const = default;
};

struct Table {
  std::string name;
  std::vector<Column> columns;
  std::vector<std::string> primaryKey;
  std::vector<Index> indices;
};

// The shared Timestamps spread: integer time_created and time_updated columns,
// both non-null and defaulting to the current wall-clock millisecond value.
const Column &timeCreated();
const Column &timeUpdated();

const Table &kv();
const Table &workspace();
const Table &machine();
const Table &credential();
const Table &permission();
const Table &envSecret();
const Table &eventSequence();
const Table &event();
const Table &job();
const Table &account();
const Table &accountState();
const Table &controlAccount();
const Table &space();
const Table &blobV2();
const Table &artifact();
const Table &automation();
const Table &worktree();
const Table &project();
const Table &projectDirectory();
const Table &codeModeReplSession();
const Table &codeModeReplBlob();
const Table &codeModeReplBlobRef();
const Table &sessionV2();
const Table &sessionMessage();
const Table &sessionPart();
const Table &sessionInbox();
const Table &instructionEntry();
const Table &instructionBlob();
const Table &instructionState();
const Table &legacyBlob();
const Table &legacyBlobRef();
const Table &blobRef();
const Table &sessionAsset();

}  // namespace lazycode::schema::database
