#pragma once

#include <optional>
#include <string>

#include "schema/codec.hpp"
#include "schema/permission.hpp"
#include "schema/session.hpp"
#include "schema/session_fork.hpp"
#include "schema/session_metadata.hpp"

namespace lazycode::schema::session_info {

using Metadata = session_metadata::SessionMetadata;

// The stored model reference columns, before the model Ref default variant is applied.
struct ModelRow {
  std::string id;
  std::string providerID;
  std::optional<std::string> variant;

  bool operator==(const ModelRow &) const = default;
};

// The session_v2 columns read by `fromRow`, typed as Drizzle's `$inferSelect` exposes them.
struct Row {
  std::string id;
  std::string project_id;
  std::optional<std::string> workspace_id;
  std::optional<std::string> parent_id;
  std::optional<std::string> fork_session_id;
  std::optional<session_fork::Boundary> fork_boundary;
  std::string directory;
  std::optional<std::string> path;
  std::optional<std::string> title;
  std::optional<Metadata> metadata;
  double cost = 0;
  double tokens_input = 0;
  double tokens_output = 0;
  double tokens_reasoning = 0;
  double tokens_cache_read = 0;
  double tokens_cache_write = 0;
  // The persisted revert column, decoded through the legacy-compatible decoder.
  std::optional<Json> revert;
  std::optional<permission::Ruleset> permission;
  std::optional<std::string> agent;
  std::optional<ModelRow> model;
  double time_created = 0;
  double time_updated = 0;
  std::optional<double> time_busy;
  std::optional<double> time_idle;
  std::optional<double> time_viewed;
  std::optional<double> time_archived;
  std::optional<session::Outcome> idle_outcome;
};

// Maps a stored session row to the public Session.Info shape: experimental cwd
// metadata is stripped, the model variant defaults, and persisted revert state
// is normalized through the storage decoder.
session::Info fromRow(const Row &row);

}  // namespace lazycode::schema::session_info
