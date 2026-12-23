#pragma once

#include <map>
#include <string>

namespace lazycode::protocol::groups {

// The machine link's path; the server serves it as a WebSocket.
inline constexpr std::string_view MACHINE_LINK_PATH = "/api/experimental/machine/link";

// A request's headers, as sent.
using Headers = std::map<std::string, std::string>;

// Whether a request asks to become a WebSocket: a GET with
// `Upgrade: websocket` and `upgrade` among its Connection tokens.
bool isWebSocketUpgrade(const std::string &method, const Headers &headers);

// The same, for code that runs before the router matched a route: the raw
// path, up to its query string, compared as it was sent.
bool isMachineLinkUpgrade(const std::string &method, const std::string &url, const Headers &headers);

}  // namespace lazycode::protocol::groups
