#include "protocol/groups/usage.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeUsageGroup() {
  Group group{"server.usage", "usage", "Experimental usage limit routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/usage/limits",
      .operationId = "experimental.usage.limits",
      .summary = "Get usage limits",
      .description = "Return the OpenCode Go allowance and Console budgets of the OpenCode Console workspace "
                     "the location is signed in to, or null when it isn't signed in.",
      .tags = {"usage"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<UsageLimits.Info | null>",
      .errors = {"ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
