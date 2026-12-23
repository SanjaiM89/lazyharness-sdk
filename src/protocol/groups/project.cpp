#include "protocol/groups/project.hpp"

namespace lazycode::protocol::groups {

std::optional<bool> booleanFromString(std::string_view value) {
  if (value == "true") return true;
  if (value == "false") return false;
  return std::nullopt;
}

Group makeProjectGroup() {
  Group group{"server.project", "project", "Project routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/project",
      .operationId = "project.list",
      .summary = "List projects",
      .description = "List known projects. Archived projects are excluded unless archived=true.",
      .tags = {"project"},
      .query = {QueryParameter{"archived", "BooleanFromString", std::nullopt, false,
                               "Set to true to include archived projects."}},
      .success = "Array<Project.Info>",
  });
  group.routes.push_back(Route{
      .method = Method::patch,
      .path = "/api/project/:projectID",
      .operationId = "project.update",
      .summary = "Update project",
      .description = "Update the project canonical directory, display metadata, and workspace commands.",
      .tags = {"project"},
      .params = {{"projectID", "Project.ID"}},
      .requestBody = "Project.UpdateInput",
      .success = "Project.Info",
      .errors = {"ProjectNotFoundError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
