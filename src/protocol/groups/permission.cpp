#include "protocol/groups/permission.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makePermissionGroup() {
  Group group{"server.permission", "permission", "Experimental permission routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/permission/request",
      .operationId = "permission.request.list",
      .summary = "List pending permission requests",
      .description = "Retrieve pending permission requests for a location.",
      .tags = {"permission"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Permission.Request>>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/permission/saved",
      .operationId = "permission.saved.list",
      .summary = "List saved permissions",
      .description = "Retrieve saved permissions, optionally filtered by project.",
      .tags = {"permission"},
      .query = {QueryParameter{"projectID", "Project.ID", std::nullopt, false,
                               "Project whose saved permissions to list. Defaults to the project of the "
                               "requested location."}},
      .success = "{ data: Array<PermissionSaved.Info> }",
  });
  group.routes.push_back(Route{
      .method = Method::patch,
      .path = "/api/permission/saved/:id",
      .operationId = "permission.saved.update",
      .summary = "Update saved permission",
      .description = "Change the action or resource of a saved permission. Fails with a conflict when the "
                     "project already has a saved permission with the same action and resource.",
      .tags = {"permission"},
      .params = {{"id", "PermissionSaved.ID"}},
      .requestBody = "{ action?: string, resource?: string }",
      .success = "{ data: PermissionSaved.Info }",
      .errors = {"PermissionSavedNotFoundError", "ConflictError"},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/permission/saved/:id",
      .operationId = "permission.saved.remove",
      .summary = "Remove saved permission",
      .description = "Remove a saved permission by ID.",
      .tags = {"permission"},
      .params = {{"id", "PermissionSaved.ID"}},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/permission",
      .operationId = "session.permission.create",
      .summary = "Create permission request",
      .description = "Evaluate and, when approval is required, create a permission request for a session.",
      .tags = {"permission"},
      .params = {{"sessionID", "Session.ID"}},
      .requestBody = "{ id?: Permission.ID, action, resources, save, metadata, source, agent?: Agent.ID }",
      .success = "{ data: { id: Permission.ID, effect: Permission.Effect } }",
      .errors = {"SessionNotFoundError", "ConflictError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/permission",
      .operationId = "session.permission.list",
      .summary = "List session permission requests",
      .description = "Retrieve pending permission requests owned by a session.",
      .tags = {"permission"},
      .params = {{"sessionID", "Session.ID"}},
      .success = "{ data: Array<Permission.Request> }",
      .errors = {"SessionNotFoundError", "LocationNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/session/:sessionID/permission/:requestID",
      .operationId = "session.permission.get",
      .summary = "Get permission request",
      .description = "Retrieve a pending permission request owned by a session.",
      .tags = {"permission"},
      .params = {{"sessionID", "Session.ID"}, {"requestID", "Permission.ID"}},
      .success = "{ data: Permission.Request }",
      .errors = {"SessionNotFoundError", "PermissionNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/session/:sessionID/permission/:requestID/reply",
      .operationId = "session.permission.reply",
      .summary = "Reply to pending permission request",
      .description = "Respond to a pending permission request owned by a session.",
      .tags = {"permission"},
      .params = {{"sessionID", "Session.ID"}, {"requestID", "Permission.ID"}},
      .requestBody = "{ decision: Permission.Reply, message?: string }",
      .errors = {"SessionNotFoundError", "PermissionNotFoundError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
