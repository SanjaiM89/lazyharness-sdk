#pragma once

#include <map>
#include <string>
#include <string_view>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

inline constexpr std::string_view PTY_CONNECT_TICKET_QUERY = "ticket";
inline constexpr std::string_view PTY_CONNECT_TOKEN_HEADER = "x-opencode-ticket";
inline constexpr std::string_view PTY_CONNECT_TOKEN_HEADER_VALUE = "1";
inline constexpr std::string_view PTY_CONNECT_PATH = "/api/pty/:ptyID/connect";

// Whether a request is a PTY connect path carrying a ticket.
bool hasPtyConnectTicketURL(std::string_view pathname, const std::map<std::string, std::string> &query);

// server.pty: experimental location-scoped PTY routes.
Group makePtyGroup();

}  // namespace lazycode::protocol::groups
