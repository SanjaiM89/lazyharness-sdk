#include "protocol/groups/experimental/browser_tunnel.hpp"

#include <string>
#include <string_view>

namespace lazycode::protocol::groups {

namespace {

std::string_view header(const Headers &headers, std::string_view name) {
  const auto found = headers.find(std::string(name));
  return found == headers.end() ? std::string_view() : std::string_view(found->second);
}

bool hasTicket(const Headers &headers) {
  const std::string_view ticket = header(headers, BROWSER_TUNNEL_TICKET_HEADER);
  return ticket.find_first_not_of(" \t") != std::string_view::npos;
}

}  // namespace

bool hasBrowserTunnelUpgrade(const std::string &method, const std::string &url, const Headers &headers) {
  return std::string_view(url).substr(0, url.find('?')) == BROWSER_TUNNEL_PATH && isWebSocketUpgrade(method, headers) &&
         hasTicket(headers);
}

Route browserTunnelEndpoint() {
  return Route{
      .method = Method::get,
      .path = std::string(BROWSER_TUNNEL_PATH),
      .operationId = "experimental.browser.tunnel",
      .summary = "Open a browser attachment binary stream tunnel",
      .description = "Upgrade to a binary WebSocket carrying multiplexed TCP streams for one live desktop "
                     "browser attachment. Requires a short-lived, single-use attachment-bound ticket in the "
                     "x-opencode-browser-ticket header minted through authenticated browser RPC. Never accepts "
                     "a session ID or browser cookie alone. Experimental: may change without compatibility "
                     "guarantees.",
      .tags = {"experimental"},
      .success = "boolean",
      .errors = {"ForbiddenError"},
      .extensions = Json{{"x-websocket", true}},
  };
}

}  // namespace lazycode::protocol::groups
