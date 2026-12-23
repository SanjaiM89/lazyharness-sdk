#include "protocol/groups/machine.hpp"

#include <algorithm>
#include <cctype>
#include <string_view>

namespace lazycode::protocol::groups {

namespace {

std::string lowercase(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string_view header(const Headers &headers, std::string_view name) {
  const auto found = headers.find(std::string(name));
  return found == headers.end() ? std::string_view() : std::string_view(found->second);
}

}  // namespace

bool isWebSocketUpgrade(const std::string &method, const Headers &headers) {
  if (method != "GET") return false;
  if (lowercase(header(headers, "upgrade")) != "websocket") return false;
  const std::string_view connection = header(headers, "connection");
  size_t start = 0;
  while (start <= connection.size()) {
    const size_t comma = connection.find(',', start);
    const std::string_view token =
        connection.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
    const size_t first = token.find_first_not_of(" \t");
    const size_t last = token.find_last_not_of(" \t");
    if (first != std::string_view::npos && lowercase(token.substr(first, last - first + 1)) == "upgrade") return true;
    if (comma == std::string_view::npos) break;
    start = comma + 1;
  }
  return false;
}

bool isMachineLinkUpgrade(const std::string &method, const std::string &url, const Headers &headers) {
  return std::string_view(url).substr(0, url.find('?')) == MACHINE_LINK_PATH && isWebSocketUpgrade(method, headers);
}

bool hasMachineFileTicketURL(std::string_view pathname, const std::map<std::string, std::string> &query) {
  const auto ticket = query.find(std::string(MACHINE_FILE_TICKET_QUERY));
  return pathname == MACHINE_FILE_READ_PATH && ticket != query.end() && !ticket->second.empty();
}

Route machineLinkEndpoint() {
  return Route{
      .method = Method::get,
      .path = std::string(MACHINE_LINK_PATH),
      .operationId = "experimental.machine.link",
      .summary = "Connect a machine",
      .description = "Upgrade to a WebSocket that carries a machine's link to this server: binary "
                     "messages only, each at most 65,535 bytes. It takes no server password. The link's own "
                     "handshake, which starts with the machine's first message, is the only way in: it admits "
                     "a key this server has paired or a valid join string, and closes the socket on anything "
                     "else without saying why. Behind the machines flag; without it the route does not exist. "
                     "Experimental: may change without compatibility guarantees.",
      .tags = {"experimental"},
      .success = "boolean",
      .extensions = Json{{"x-websocket", true}},
  };
}

std::vector<Route> machineEndpoints() {
  std::vector<Route> out;
  out.push_back(machineLinkEndpoint());
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/machine",
      .operationId = "experimental.machine.list",
      .summary = "List machines",
      .description = "List known machines and the status of each. Behind the machines flag. Experimental: may "
                     "change without compatibility guarantees.",
      .tags = {"experimental"},
      .success = "{ data: Array<Machine.Info> }",
      .errors = {"ForbiddenError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/machine",
      .operationId = "experimental.machine.add",
      .summary = "Add or invite a machine",
      .description = "Add a machine by name if it does not exist, then create a single-use join string "
                     "carrying the given reach addresses. Behind the machines flag. Experimental: may change "
                     "without compatibility guarantees.",
      .tags = {"experimental"},
      .requestBody = "Machine.AddPayload",
      .success = "{ data: Machine.Invite }",
      .errors = {"InvalidRequestError", "ForbiddenError", "MachineNotFoundError", "ConflictError"},
  });
  out.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/machine/:name",
      .operationId = "experimental.machine.remove",
      .summary = "Remove a machine",
      .description = "Forget a machine by name, closing any live link and revoking its key. Behind the "
                     "machines flag. Experimental: may change without compatibility guarantees.",
      .tags = {"experimental"},
      .params = {{"name", "string"}},
      .errors = {"ForbiddenError", "MachineNotFoundError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/machine/:name/update",
      .operationId = "experimental.machine.update",
      .summary = "Update a machine's worker",
      .description = "Ask an online machine's worker to update itself to a version, fetched and verified "
                     "from its own update source, and return its first answer. `drain` (the default) waits "
                     "for running commands and port forwards to finish; `force` stops them. The machine lists "
                     "the new version once it reconnects. An invalid version is a 400 InvalidRequestError, a "
                     "worker that refuses is a 409 ConflictError, and an offline machine or one that does not "
                     "answer is a 503 ServiceUnavailableError. Behind the machines flag. Experimental: may "
                     "change without compatibility guarantees.",
      .tags = {"experimental"},
      .params = {{"name", "string"}},
      .requestBody = "Machine.UpdatePayload",
      .success = "{ data: Machine.UpdateResult }",
      .errors = {"InvalidRequestError", "ForbiddenError", "MachineNotFoundError", "ConflictError",
                 "ServiceUnavailableError"},
  });
  out.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/machine/file/ticket",
      .operationId = "experimental.machine.file.ticket",
      .summary = "Create a machine file URL",
      .description = "Create a read URL for one machine path that media elements can load without "
                     "credentials. With a server password it carries a ticket valid for an hour, across any "
                     "number of range requests, for that exact path only; changing the password revokes it. A "
                     "path that is not a machine path is a 400 InvalidRequestError; the machine need not be "
                     "online. Behind the machines flag. Experimental: may change without compatibility "
                     "guarantees.",
      .tags = {"experimental"},
      .query = {QueryParameter{"path", "string", std::nullopt, false,
                               "A machine or workspace path, absolute or from its home: `gpu:/work/a.png`, "
                               "`gpu:~/a.png`, `win:C:/Users/a.png`, `wrk_…:/workspace/a.png`."}},
      .success = "{ data: Machine.FileTicket }",
      .errors = {"InvalidRequestError", "ForbiddenError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = std::string(MACHINE_FILE_READ_PATH),
      .operationId = "experimental.machine.file.read",
      .summary = "Read a machine file",
      .description = "Stream one file on a paired machine or in a workspace with the same ETag, "
                     "Last-Modified and single-range support as fs.read. A workspace is woken by the read. A "
                     "relative path is a 400 InvalidRequestError, a ticket that is invalid, expired or for "
                     "another path a 401 UnauthorizedError, a file the machine may not open a 403 "
                     "ForbiddenError, an unknown machine or workspace or a missing file a 404, any other "
                     "refusal by the machine a 409 ConflictError with its reason, and an offline machine or a "
                     "workspace that cannot be woken a 503 ServiceUnavailableError. Behind the machines flag. "
                     "Experimental: may change without compatibility guarantees.",
      .tags = {"experimental"},
      .query = {QueryParameter{"path", "string", std::nullopt, false,
                               "A machine or workspace path, absolute or from its home: `gpu:/work/a.png`, "
                               "`gpu:~/a.png`, `win:C:/Users/a.png`, `wrk_…:/workspace/a.png`."},
                QueryParameter{std::string(MACHINE_FILE_TICKET_QUERY), "string", std::nullopt, false,
                               "A ticket from experimental.machine.file.ticket for this exact path, which "
                               "authorizes the read without the usual credentials."}},
      .success = "Uint8Array",
      .successContentType = "application/octet-stream",
      .errors = {"InvalidRequestError", "ForbiddenError", "MachineNotFoundError", "FileNotFoundError",
                 "ConflictError", "ServiceUnavailableError", "UnauthorizedError"},
  });
  out.push_back(Route{
      .method = Method::get,
      .path = "/api/experimental/machine/file/list",
      .operationId = "experimental.machine.file.list",
      .summary = "List a machine directory",
      .description = "List the files and directories directly in a directory on a paired machine or in a "
                     "workspace, directories first. A symlink is listed as what it points to, and a dangling "
                     "one is left out. Errors as in file.read. Behind the machines flag. Experimental: may "
                     "change without compatibility guarantees.",
      .tags = {"experimental"},
      .query = {QueryParameter{"path", "string", std::nullopt, false,
                               "A machine or workspace path, absolute or from its home: `gpu:/work/a.png`, "
                               "`gpu:~/a.png`, `win:C:/Users/a.png`, `wrk_…:/workspace/a.png`."}},
      .success = "{ data: Array<Machine.FileEntry> }",
      .errors = {"InvalidRequestError", "ForbiddenError", "MachineNotFoundError", "FileNotFoundError",
                 "ConflictError", "ServiceUnavailableError"},
  });
  return out;
}

}  // namespace lazycode::protocol::groups
