#include "protocol/groups/command.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeCommandGroup() {
  Group group{"server.command", "command", "Experimental command routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/command",
      .operationId = "command.list",
      .summary = "List commands",
      .description = "Retrieve currently registered commands.",
      .tags = {"command"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Command.Info>>",
  });
  return group;
}

}  // namespace lazycode::protocol::groups
