#include "protocol/groups/worktree.hpp"

#include <string>
#include <utility>

namespace lazycode::protocol::groups {

Group makeWorktreeGroup() {
  Group group{"server.worktree", "worktree", "Project-based worktree management routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/worktree",
      .operationId = "worktree.list",
      .summary = "List worktrees",
      .description = "Return the project's saved worktree inventory without loading configuration or running "
                     "discovery.",
      .tags = {"worktree"},
      .query = {QueryParameter{"projectID", "Project.ID", std::nullopt, false, std::nullopt}},
      .success = "Worktree.List",
      .errors = {"ProjectNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/worktree",
      .operationId = "worktree.create",
      .summary = "Create worktree",
      .description = "Load the project's canonical configuration, create a local worktree using its selected "
                     "strategy, then run the project's setup script.",
      .tags = {"worktree"},
      .requestBody = "Worktree.CreateInput",
      .success = "Worktree.Info",
      .errors = {"WorktreeError", "ProjectNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/worktree",
      .operationId = "worktree.remove",
      .summary = "Remove worktree",
      .description = "Load the project's canonical configuration and remove a saved worktree using its "
                     "recorded strategy.",
      .tags = {"worktree"},
      .requestBody = "Worktree.RemoveInput",
      .errors = {"WorktreeError", "ProjectNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/worktree/refresh",
      .operationId = "worktree.refresh",
      .summary = "Refresh worktrees",
      .description = "Load the project's canonical configuration, discover worktrees across known checkout "
                     "roots using all available strategies, and reconcile saved state.",
      .tags = {"worktree"},
      .requestBody = "{ projectID: Project.ID }",
      .errors = {"WorktreeError", "ProjectNotFoundError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups

namespace lazycode::schema {

using lazycode::protocol::groups::WorktreeError;

WorktreeError Codec<WorktreeError>::decode(const Json &value) {
  ObjectDecoder fields(value);
  const std::string type = fields.required<std::string>("_tag");
  if (type != "WorktreeError") fields.fail("_tag", "expected WorktreeError");
  WorktreeError out;
  const std::string name = fields.required<std::string>("name");
  if (name != "WorktreeError") fields.fail("name", "expected WorktreeError");
  ObjectDecoder data(value.at("data"));
  out.data.message = data.required<std::string>("message");
  out.data.forceRequired = data.optional<bool>("forceRequired");
  return out;
}

Json Codec<WorktreeError>::encode(const WorktreeError &value) {
  Json data = Json::object();
  data["message"] = value.data.message;
  put(data, "forceRequired", value.data.forceRequired);
  return Json{{"_tag", "WorktreeError"}, {"name", "WorktreeError"}, {"data", std::move(data)}};
}

}  // namespace lazycode::schema
