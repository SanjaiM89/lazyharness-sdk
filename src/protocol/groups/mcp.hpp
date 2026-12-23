#pragma once

#include <map>
#include <string>
#include <string_view>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

inline constexpr std::string_view MCP_CLIENT_PATH = "/api/experimental/client-mcp";

// Whether a request is a client MCP path carrying a connect ticket.
bool hasMcpClientTicketURL(std::string_view pathname, const std::map<std::string, std::string> &query);

// server.mcp: MCP server and resource routes.
Group makeMcpGroup();

}  // namespace lazycode::protocol::groups
