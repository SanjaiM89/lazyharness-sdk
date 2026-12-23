#include "protocol/groups/credential.hpp"

namespace lazycode::protocol::groups {

Group makeCredentialGroup() {
  Group group{"server.credential", "credential", "", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/credential",
      .operationId = "credential.list",
      .summary = "List credentials",
      .description = "List every stored integration credential, including its secret value.",
      .tags = {"credential"},
      .success = "{ data: Array<Credential.Entry> }",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/credential",
      .operationId = "credential.create",
      .summary = "Create credential",
      .description = "Store an integration credential. It becomes the integration's active credential unless "
                     "activate is false and the integration already has one. Fails with a conflict when the "
                     "requested ID already exists, and with an invalid request when an `integration.connect` "
                     "policy denies the integration.",
      .tags = {"credential"},
      .requestBody = "Credential.CreateInput",
      .success = "{ data: Credential.Entry }",
      .errors = {"ConflictError", "InvalidRequestError"},
  });
  group.routes.push_back(Route{
      .method = Method::patch,
      .path = "/api/credential/:credentialID",
      .operationId = "credential.update",
      .summary = "Update credential",
      .description = "Update a stored credential label.",
      .tags = {"credential"},
      .params = {{"credentialID", "Credential.ID"}},
      .requestBody = "{ label: string }",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/credential/:credentialID/activate",
      .operationId = "credential.activate",
      .summary = "Activate credential",
      .description = "Activate a stored integration credential.",
      .tags = {"credential"},
      .params = {{"credentialID", "Credential.ID"}},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/credential/:credentialID",
      .operationId = "credential.remove",
      .summary = "Remove credential",
      .description = "Remove a stored integration credential.",
      .tags = {"credential"},
      .params = {{"credentialID", "Credential.ID"}},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
