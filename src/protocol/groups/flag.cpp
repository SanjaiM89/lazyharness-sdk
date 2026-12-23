#include "protocol/groups/flag.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeFlagGroup() {
  Group group{"server.flag", "flag", "Experimental feature flag routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/flag",
      .operationId = "experimental.flag.get",
      .summary = "Get feature flags",
      .description = "Experimental. Return the resolved feature flags the location's clients may act on, keyed "
                     "by flag name. Flags not listed are off.",
      .tags = {"flag"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Record<string, boolean>>",
  });
  return group;
}

}  // namespace lazycode::protocol::groups
