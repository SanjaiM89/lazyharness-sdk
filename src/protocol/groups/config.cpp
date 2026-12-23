#include "protocol/groups/config.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeConfigGroup() {
  Group group{"server.config", "config", "Location-scoped configuration routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/config",
      .operationId = "config.get",
      .summary = "Get configuration",
      .description = "Return configuration documents and discovery sources for the requested location, from "
                     "lowest to highest priority.",
      .tags = {"config"},
      .query = {locationQueryParameter()},
      .success = "Array<Config.Entry>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/config/shell",
      .operationId = "config.shells",
      .summary = "List available shells",
      .description = "Return shells available to terminal and agent execution.",
      .tags = {"config"},
      .success = "Array<ConfigShell.Option>",
  });
  group.routes.push_back(Route{
      .method = Method::patch,
      .path = "/api/experimental/config",
      .operationId = "experimental.config.update",
      .summary = "Update global configuration",
      .description = "Patch supported fields in the highest-precedence global configuration document.",
      .tags = {"config"},
      .requestBody = "Config.Patch",
  });
  return group;
}

}  // namespace lazycode::protocol::groups
