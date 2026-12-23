#include "protocol/groups/debug.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeDebugGroup() {
  Group group{"server.debug", "debug", "", {}};
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/debug/heap-dump",
      .operationId = "debug.heapDump",
      .summary = "Write a heap snapshot",
      .description = "Write a JavaScript heap snapshot of the server process into its log directory, or the "
                     "requested directory, and return the server-local path once the file is complete. Pauses "
                     "the server while the heap serializes and can temporarily increase its memory use. The "
                     "snapshot can contain credentials, prompts, and file contents.",
      .tags = {"debug"},
      .query = {QueryParameter{"directory", "string", std::nullopt, false,
                               "Absolute server-local directory to write the snapshot into, created when "
                               "missing. Defaults to the server's log directory."}},
      .success = "Debug.HeapSnapshot",
      .errors = {"InvalidRequestError", "UnknownError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/debug/location",
      .operationId = "debug.location.list",
      .summary = "List loaded locations",
      .description = "List locations currently loaded by the server.",
      .tags = {"debug"},
      .success = "Array<Location.PublicRef>",
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/debug/location",
      .operationId = "debug.location.evict",
      .summary = "Evict a loaded location",
      .description = "Dispose the requested location's cached services so its next use boots them fresh.",
      .tags = {"debug"},
      .query = {locationQueryParameter()},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
