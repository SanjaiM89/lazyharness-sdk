#pragma once

#include <string_view>

#include "protocol/api.hpp"
#include "protocol/groups/machine.hpp"

namespace lazycode::protocol::groups {

inline constexpr std::string_view BROWSER_TUNNEL_PATH = "/api/experimental/browser/tunnel";
inline constexpr std::string_view BROWSER_TUNNEL_TICKET_HEADER = "x-opencode-browser-ticket";
inline constexpr std::string_view BROWSER_TUNNEL_SESSION_HEADER = "x-opencode-browser-session";
inline constexpr std::string_view BROWSER_TUNNEL_CONNECTION_HEADER = "x-opencode-browser-connection";
inline constexpr std::string_view BROWSER_TUNNEL_PROTOCOL_HEADER = "x-opencode-browser-protocol";
inline constexpr int BROWSER_TUNNEL_PROTOCOL_VERSION = 1;

// Whether a request targets the browser stream tunnel upgrade with a non-empty
// ticket header. The raw path is compared before any query string so URL
// normalization cannot alias another route.
bool hasBrowserTunnelUpgrade(const std::string &method, const std::string &url, const Headers &headers);

// browser.tunnel lives in the experimental group (see experimental.ts).
Route browserTunnelEndpoint();

}  // namespace lazycode::protocol::groups
