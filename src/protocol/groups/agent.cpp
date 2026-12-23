#include "protocol/groups/agent.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeAgentGroup() {
  Group group{"server.agent", "agent", "", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/agent",
      .operationId = "agent.list",
      .summary = "List agents",
      .description = "Retrieve currently registered agents.",
      .tags = {"agent"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Agent.Info>>",
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/agent/:agentID",
      .operationId = "agent.get",
      .summary = "Get agent",
      .description = "Retrieve a single currently registered agent.",
      .tags = {"agent"},
      .params = {{"agentID", "Agent.ID"}},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Agent.Info>",
      .errors = {"AgentNotFoundError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
