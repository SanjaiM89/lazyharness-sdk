#pragma once

#include <map>
#include <string_view>

#include "protocol/api.hpp"
#include "protocol/groups/pty.hpp"

namespace lazycode::protocol::groups {

inline constexpr std::string_view PERSISTENT_PTY_CONNECT_PATH = "/api/experimental/persistent-pty/:ptyID/connect";

// Whether a request is a persistent PTY connect path carrying a ticket.
bool hasPersistentPtyConnectTicketURL(std::string_view pathname,
                                      const std::map<std::string, std::string> &query);

// server.experimental: the persistent PTY prototype.
Group makePersistentPtyGroup();

}  // namespace lazycode::protocol::groups
