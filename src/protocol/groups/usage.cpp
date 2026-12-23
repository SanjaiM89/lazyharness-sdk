#include "protocol/groups/usage.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeUsageGroup() {
  Group group{"server.usage", "usage", "Experimental usage limit routes.", {}};
  group.routes.push_back(Route{
      Method::get,
      "/api/experimental/usage/limits",
      "experimental.usage.limits",
      "Get usage limits",
      "Return the OpenCode Go allowance and Console budgets of the OpenCode Console workspace the location is "
      "signed in to, or null when it isn't signed in.",
      {"usage"},
      {locationQueryParameter()},
      std::nullopt,
      "Location.Response<UsageLimits.Info | null>",
      {"ServiceUnavailableError"}});
  return group;
}

}  // namespace lazycode::protocol::groups
