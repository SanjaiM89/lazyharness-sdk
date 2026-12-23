#include "protocol/groups/form.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeFormGroup() {
  Group group{"server.form", "form", "Location form routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/form",
      .operationId = "form.list",
      .summary = "List pending forms",
      .description = "Retrieve pending forms for a location.",
      .tags = {"form"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Form.Info>>",
  });
  return group;
}

}  // namespace lazycode::protocol::groups
