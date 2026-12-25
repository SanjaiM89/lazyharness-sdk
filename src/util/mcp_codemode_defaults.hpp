#pragma once

#include "schema/mcp.hpp"

namespace lazycode::util::mcp_codemode_defaults {

// Header PostHog reads to disable its server-side Code Mode without changing the URL, which stored credentials are
// keyed by.
inline constexpr const char *POSTHOG_MODE_HEADER = "x-posthog-mcp-mode";

// Applies Code Mode defaults for known MCP servers, leaving any server with `codemode` already configured
// untouched. These servers are Code Mode themselves, so OpenCode Code Mode is turned off for them; PostHog wraps
// all of its tools in one server-side Code Mode tool unless the client asks for "tools" mode, so OpenCode Code Mode
// stays on and PostHog's is turned off.
void apply(schema::mcp::ServerConfig &server);

}  // namespace lazycode::util::mcp_codemode_defaults
