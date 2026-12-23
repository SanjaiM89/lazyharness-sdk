#include "protocol/groups/pty.hpp"

#include <map>
#include <string>
#include <string_view>

#include "protocol/groups/location.hpp"

namespace lazycode::protocol::groups {

namespace {

bool matchesConnectPath(std::string_view pathname) {
  constexpr std::string_view prefix = "/api/pty/";
  constexpr std::string_view suffix = "/connect";
  if (!pathname.starts_with(prefix) || !pathname.ends_with(suffix)) return false;
  const std::string_view id = pathname.substr(prefix.size(), pathname.size() - prefix.size() - suffix.size());
  return !id.empty() && id.find('/') == std::string_view::npos;
}

}  // namespace

bool hasPtyConnectTicketURL(std::string_view pathname, const std::map<std::string, std::string> &query) {
  const auto ticket = query.find(std::string(PTY_CONNECT_TICKET_QUERY));
  return matchesConnectPath(pathname) && ticket != query.end() && !ticket->second.empty();
}

Group makePtyGroup() {
  Group group{"server.pty", "pty", "Experimental location-scoped PTY routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/pty",
      .operationId = "pty.list",
      .summary = "List PTY sessions",
      .description = "List PTY sessions for a location, including exited sessions retained until removal.",
      .tags = {"pty"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Pty.Info>>",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/pty",
      .operationId = "pty.create",
      .summary = "Create PTY session",
      .description = "Create a pseudo-terminal session for a location.",
      .tags = {"pty"},
      .query = {locationQueryParameter()},
      .requestBody = "Pty.CreateInput",
      .success = "Location.Response<Pty.Info>",
      .errors = {"ServiceUnavailableError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/pty/:ptyID",
      .operationId = "pty.get",
      .summary = "Get PTY session",
      .description = "Get one PTY session, including its exit code once exited.",
      .tags = {"pty"},
      .params = {{"ptyID", "Pty.ID"}},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Pty.Info>",
      .errors = {"PtyNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::put,
      .path = "/api/pty/:ptyID",
      .operationId = "pty.update",
      .summary = "Update PTY session",
      .description = "Update the title or viewport size of one PTY session.",
      .tags = {"pty"},
      .params = {{"ptyID", "Pty.ID"}},
      .query = {locationQueryParameter()},
      .requestBody = "Pty.UpdateInput",
      .success = "Location.Response<Pty.Info>",
      .errors = {"PtyNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/pty/:ptyID",
      .operationId = "pty.remove",
      .summary = "Remove PTY session",
      .description = "Terminate and remove one PTY session.",
      .tags = {"pty"},
      .params = {{"ptyID", "Pty.ID"}},
      .query = {locationQueryParameter()},
      .errors = {"PtyNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/pty/:ptyID/connect-token",
      .operationId = "pty.connect.token",
      .summary = "Create PTY WebSocket token",
      .description = "Create a short-lived single-use ticket for opening a PTY WebSocket connection.",
      .tags = {"pty"},
      .params = {{"ptyID", "Pty.ID"}},
      .query = {locationQueryParameter()},
      .success = "Location.Response<PtyTicket.ConnectToken>",
      .errors = {"ForbiddenError", "PtyNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = std::string(PTY_CONNECT_PATH),
      .operationId = "pty.connect",
      .summary = "Connect to PTY session",
      .description = "Establish a WebSocket connection streaming PTY output and accepting terminal input.",
      .tags = {"pty"},
      .params = {{"ptyID", "Pty.ID"}},
      .query = {QueryParameter{"location[directory]", "string", std::nullopt, false,
                               "Absolute path of the location directory. Omit to use the server's default "
                               "location."},
                QueryParameter{"cursor", "string", std::nullopt, false,
                               "Output offset to replay from. Use -1 to start at the current end; omit to "
                               "replay all retained output."},
                QueryParameter{std::string(PTY_CONNECT_TICKET_QUERY), "string", std::nullopt, false,
                               "Single-use ticket from pty.connect.token, which authorizes the connection "
                               "without the usual credentials."}},
      .success = "boolean",
      .errors = {"ForbiddenError", "PtyNotFoundError", "LocationNotFoundError"},
      .extensions = Json{{"x-websocket", true}},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
