#include "protocol/groups/provider.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeProviderGroup() {
  Group group{"server.provider", "provider", "Experimental provider routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/provider",
      .operationId = "provider.list",
      .summary = "List providers",
      .description = "Retrieve active AI providers so clients can show provider availability and configuration.",
      .tags = {"provider"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Provider.Info>>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/provider/:providerID",
      .operationId = "provider.get",
      .summary = "Get provider",
      .description = "Retrieve a single AI provider so clients can inspect its availability and endpoint settings.",
      .tags = {"provider"},
      .params = {{"providerID", "Provider.ID"}},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Provider.Info>",
      .errors = {"ProviderNotFoundError", "ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
