#include "protocol/groups/shell.hpp"

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

Group makeShellGroup() {
  Group group{"server.shell", "shell", "Location-scoped shell command routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/shell",
      .operationId = "shell.list",
      .summary = "List running shell commands",
      .description = "List currently running shell commands for a location. Exited commands are not included.",
      .tags = {"shell"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Shell.Info>>",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/shell",
      .operationId = "shell.create",
      .summary = "Run shell command",
      .description = "Spawn one non-interactive shell command for a location. Combined stdout/stderr is "
                     "captured to a file pageable via output.",
      .tags = {"shell"},
      .query = {locationQueryParameter()},
      .requestBody = "Shell.CreateInput",
      .success = "Location.Response<Shell.Info>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/shell/:id",
      .operationId = "shell.get",
      .summary = "Get shell command",
      .description = "Get one shell command, including its status and exit code once exited.",
      .tags = {"shell"},
      .params = {{"id", "Shell.ID"}},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Shell.Info>",
      .errors = {"ShellNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/shell/:id/output",
      .operationId = "shell.output",
      .summary = "Read shell output",
      .description = "Page through captured combined output by absolute byte cursor.",
      .tags = {"shell"},
      .params = {{"id", "Shell.ID"}},
      .query = {locationQueryParameter(),
                QueryParameter{"cursor", "number", std::nullopt, false, "Byte offset to read from. Defaults to 0."},
                QueryParameter{"limit", "number", std::nullopt, false,
                               "Maximum number of bytes to return. Defaults to 65536."}},
      .success = "Location.Response<Shell.Output>",
      .errors = {"ShellNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/shell/:id",
      .operationId = "shell.remove",
      .summary = "Remove shell command",
      .description = "Terminate and remove one shell command and its retained output.",
      .tags = {"shell"},
      .params = {{"id", "Shell.ID"}},
      .query = {locationQueryParameter()},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
