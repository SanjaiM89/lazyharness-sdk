#include "protocol/groups/flag.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeFlagGroup() {
  Group group{"server.flag", "flag", "Experimental feature flag routes.", {}};
  group.routes.push_back(Route{
      Method::get,
      "/api/experimental/flag",
      "experimental.flag.get",
      "Get feature flags",
      "Experimental. Return the resolved feature flags the location's clients may act on, keyed by flag name. "
      "Flags not listed are off.",
      {"flag"},
      {locationQueryParameter()},
      std::nullopt,
      "Location.Response<Record<string, boolean>>",
      {}});
  return group;
}

}  // namespace lazycode::protocol::groups
