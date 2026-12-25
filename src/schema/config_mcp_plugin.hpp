#pragma once

#include <map>
#include <string>
#include <vector>

#include "schema/config.hpp"
#include "schema/mcp.hpp"

namespace lazycode::schema::config_mcp_plugin {

// Resolves MCP servers from config documents: global timeout defaults merge in
// config order, later documents replace same-named servers, and each server's
// own timeout fields override the merged defaults.
std::map<std::string, mcp::ServerConfig> resolveServers(const std::vector<config::Entry> &entries);

}  // namespace lazycode::schema::config_mcp_plugin
