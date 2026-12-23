#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// The machine link's path; the server serves it as a WebSocket.
inline constexpr std::string_view MACHINE_LINK_PATH = "/api/experimental/machine/link";
inline constexpr std::string_view MACHINE_FILE_READ_PATH = "/api/experimental/machine/file/read";
inline constexpr std::string_view MACHINE_FILE_TICKET_QUERY = "ticket";

// A request's headers, as sent.
using Headers = std::map<std::string, std::string>;

// Whether a request asks to become a WebSocket: a GET with
// `Upgrade: websocket` and `upgrade` among its Connection tokens.
bool isWebSocketUpgrade(const std::string &method, const Headers &headers);

// The same, for code that runs before the router matched a route: the raw
// path, up to its query string, compared as it was sent.
bool isMachineLinkUpgrade(const std::string &method, const std::string &url, const Headers &headers);

// Whether a request reads a machine file with a ticket, which the read
// handler checks in place of credentials.
bool hasMachineFileTicketURL(std::string_view pathname, const std::map<std::string, std::string> &query);

// machine.link lives in the experimental group (see experimental.ts).
Route machineLinkEndpoint();

// The machine endpoints, registered by the experimental group.
std::vector<Route> machineEndpoints();

}  // namespace lazycode::protocol::groups
