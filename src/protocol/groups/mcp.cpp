#include "protocol/groups/mcp.hpp"

#include <map>
#include <string>

#include "protocol/groups/location.hpp"
#include "protocol/groups/pty.hpp"

namespace lazycode::protocol::groups {

bool hasMcpClientTicketURL(std::string_view pathname, const std::map<std::string, std::string> &query) {
  const auto ticket = query.find(std::string(PTY_CONNECT_TICKET_QUERY));
  return pathname == MCP_CLIENT_PATH && ticket != query.end() && !ticket->second.empty();
}

Group makeMcpGroup() {
  Group group{"server.mcp", "mcp", "MCP server and resource routes.", {}};
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/mcp",
      .operationId = "mcp.list",
      .summary = "List MCP servers",
      .description = "Retrieve configured MCP servers and their connection status.",
      .tags = {"mcp"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Array<Mcp.Server>>",
  });
  group.routes.push_back(Route{
      .method = Method::put,
      .path = "/api/experimental/mcp/:server",
      .operationId = "experimental.mcp.add",
      .summary = "Add MCP server",
      .description = "Add an MCP server at runtime or replace an existing one, connecting it immediately.",
      .tags = {"mcp"},
      .params = {{"server", "string"}},
      .query = {locationQueryParameter()},
      .requestBody = "{ config: Mcp.ServerConfig }",
  });
  group.routes.push_back(Route{
      .method = Method::delete_,
      .path = "/api/experimental/mcp/:server",
      .operationId = "experimental.mcp.remove",
      .summary = "Remove MCP server",
      .description = "Stop an MCP server and remove it from the runtime set until restart.",
      .tags = {"mcp"},
      .params = {{"server", "string"}},
      .query = {locationQueryParameter()},
      .errors = {"McpServerNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/mcp/:server/connect",
      .operationId = "experimental.mcp.connect",
      .summary = "Connect MCP server",
      .description = "Connect an MCP server at runtime, overriding a disabled configuration until restart.",
      .tags = {"mcp"},
      .params = {{"server", "string"}},
      .query = {locationQueryParameter()},
      .errors = {"McpServerNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/mcp/:server/disconnect",
      .operationId = "experimental.mcp.disconnect",
      .summary = "Disconnect MCP server",
      .description = "Disconnect an MCP server at runtime, removing its tools until reconnected.",
      .tags = {"mcp"},
      .params = {{"server", "string"}},
      .query = {locationQueryParameter()},
      .errors = {"McpServerNotFoundError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = "/api/mcp/resource",
      .operationId = "mcp.resource.catalog",
      .summary = "List MCP resources",
      .description = "Retrieve resources and resource templates from connected MCP servers.",
      .tags = {"mcp"},
      .query = {locationQueryParameter()},
      .success = "Location.Response<Mcp.ResourceCatalog>",
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/mcp/:server/app/resource",
      .operationId = "experimental.mcp.app.resource",
      .summary = "Read MCP App resource",
      .description = "Read a resource of an MCP server for its MCP App's view shown in a Session, such as the "
                     "view's own ui:// document. Resources other than ui:// ones are asked for as the "
                     "read_mcp_resource tool asks. Requires the mcp_apps flag. Experimental: may change without "
                     "compatibility guarantees.",
      .tags = {"mcp"},
      .params = {{"server", "string"}},
      .query = {locationQueryParameter()},
      .requestBody = "{ sessionID: Session.ID, uri: string }",
      .success = "Location.Response<Mcp.ResourceContent>",
      .errors = {"McpServerNotFoundError", "SessionNotFoundError", "ForbiddenError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = "/api/experimental/mcp/:server/app/call",
      .operationId = "experimental.mcp.app.call",
      .summary = "Call MCP tool from an MCP App",
      .description = "Call a tool of an MCP server for its MCP App's view shown in a Session, asking for "
                     "permission as the model's call of the tool would. Only tools the server lets its app call "
                     "run; a failed call returns a result with isError. Requires the mcp_apps flag. "
                     "Experimental: may change without compatibility guarantees.",
      .tags = {"mcp"},
      .params = {{"server", "string"}},
      .query = {locationQueryParameter()},
      .requestBody = "{ sessionID: Session.ID, name: string, arguments?: Record<string, unknown> }",
      .success = "Location.Response<Mcp.AppCallResult>",
      .errors = {"SessionNotFoundError", "ForbiddenError"},
  });
  group.routes.push_back(Route{
      .method = Method::post,
      .path = std::string(MCP_CLIENT_PATH) + "/token",
      .operationId = "experimental.mcp.client.token",
      .summary = "Create client MCP WebSocket token",
      .description = "Create a short-lived single-use ticket for opening a client MCP WebSocket connection "
                     "from a browser.",
      .tags = {"mcp"},
      .query = {locationQueryParameter(),
                QueryParameter{"name", "string", std::nullopt, false, "Name of the MCP server the client hosts."}},
      .success = "Location.Response<PtyTicket.ConnectToken>",
      .errors = {"ForbiddenError"},
  });
  group.routes.push_back(Route{
      .method = Method::get,
      .path = std::string(MCP_CLIENT_PATH),
      .operationId = "experimental.mcp.client",
      .summary = "Attach client MCP server",
      .description = "Upgrade to a WebSocket over which the client hosts an MCP server named after `name`; "
                     "its tools stay available while the socket is open. One JSON-RPC message per text frame. "
                     "Experimental: may change without compatibility guarantees.",
      .tags = {"mcp"},
      .query = {QueryParameter{"location[directory]", "string", std::nullopt, false,
                               "Absolute path of the location directory. Omit to use the server's default "
                               "location."},
                QueryParameter{"name", "string", std::nullopt, false, "Name of the MCP server the client hosts."},
                QueryParameter{std::string(PTY_CONNECT_TICKET_QUERY), "string", std::nullopt, false,
                               "Single-use ticket from experimental.mcp.client.token, which authorizes the "
                               "connection without the usual credentials."}},
      .success = "boolean",
      .errors = {"ForbiddenError", "LocationNotFoundError"},
      .extensions = Json{{"x-websocket", true}},
  });
  return group;
}

}  // namespace lazycode::protocol::groups
