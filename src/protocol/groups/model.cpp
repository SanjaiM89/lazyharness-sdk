#include "protocol/groups/model.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeModelGroup() {
  Group group{"server.model", "model", "Experimental model routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/model",
      .operationId = "model.list",
      .summary = "List models",
      .description = "Retrieve the current snapshot of available models of the requested types, chat by "
                     "default, ordered by release date within each type. The snapshot may precede initial "
                     "plugin settlement.",
      .tags = {"model"},
      .query = {locationQueryParameter(),
                QueryParameter{"types", "Array<Model.Type>", std::nullopt, false,
                               "Only list models of these types. Defaults to chat, the only type offered for "
                               "sessions."}},
      .success = "Location.Response<Array<Model.Info>>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/model/default",
      .operationId = "model.default",
      .summary = "Get default model",
      .description = "Retrieve the model used when a session has no explicit model selection.",
      .tags = {"model"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Model.Info | undefined>",
      .errors = {"ServiceUnavailableError"},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
