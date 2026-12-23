#include "protocol/groups/websearch.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeWebSearchGroup() {
  Group group{"server.websearch", "websearch", "Location-scoped web search routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/websearch/provider",
      .operationId = "websearch.providers",
      .summary = "List web search providers",
      .description = "Return the registered web search providers.",
      .tags = {"websearch"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<WebSearch.Provider>>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/websearch",
      .operationId = "websearch.query",
      .summary = "Search the web",
      .description = "Run one web search through the selected provider. Specify a provider to override the "
                     "configured default.",
      .tags = {"websearch"},
      .query = {locationQueryParameter()},
      .requestBody = "WebSearch.Input",
      .success = "Location.Response<WebSearch.Response>",
      .errors = {"InvalidRequestError", "ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
