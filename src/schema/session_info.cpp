#include "schema/session_info.hpp"

#include "schema/session_cwd.hpp"
#include "schema/session_revert.hpp"

namespace lazycode::schema::session_info {

session::Info fromRow(const Row &row) {
  session::Info out;
  out.id = row.id;
  out.projectID = row.project_id;
  if (row.title) out.title = *row.title;
  if (row.parent_id) out.parentID = *row.parent_id;
  if (row.fork_session_id && !row.fork_session_id->empty() && row.fork_boundary) {
    out.fork = session::Fork{*row.fork_session_id, *row.fork_boundary};
  }
  if (row.agent) out.agent = *row.agent;
  if (row.model) {
    model::Ref ref;
    ref.id = row.model->id;
    ref.providerID = row.model->providerID;
    ref.variant = row.model->variant ? *row.model->variant : std::string("default");
    out.model = std::move(ref);
  }
  out.cost = row.cost;
  out.tokens = token_usage::Info{
      row.tokens_input,
      row.tokens_output,
      row.tokens_reasoning,
      token_usage::Info::Cache{row.tokens_cache_read, row.tokens_cache_write},
  };
  out.location = location::Ref{row.directory, row.workspace_id};
  if (row.path && !row.path->empty()) out.subpath = *row.path;
  out.metadata = session_cwd::readStored(row.metadata).metadata;
  if (row.permission) out.permissions = *row.permission;
  if (row.revert) out.revert = session_revert::decodePersistedRevert(*row.revert);
  if (row.idle_outcome) out.outcome = *row.idle_outcome;
  out.time = session::Info::Time{
      row.time_created,
      row.time_updated,
      row.time_busy,
      row.time_idle,
      row.time_viewed,
      row.time_archived,
  };
  return out;
}

}  // namespace lazycode::schema::session_info
