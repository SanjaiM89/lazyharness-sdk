#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <asio.hpp>

#include "ai/claude_agent/tools/pending.hpp"
#include "ai/schema/tools.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::tools::server {

inline constexpr const char *NAME = "opencode";
inline constexpr const char *VERSION = "1.0.0";
inline constexpr std::int64_t MAX_RESULT_SIZE_CHARS = 500000;

// The MCP Server constructor options: name/version and the tools capability.
schema::Json info();
schema::Json capabilities();

// One tools/list entry for an OpenCode tool. The name is shortened through
// ToolNames, non-read-only tools omit read-only annotations so Claude
// serializes them, and the Anthropic metadata asks Claude Code to always load
// the tool and keep up to 500,000 characters of its result.
schema::Json tool(const ai::schema::ToolDefinition &definition);

std::vector<schema::Json> definitions(const std::vector<ai::schema::ToolDefinition> &tools);

// The `tools/list` response.
schema::Json list(const std::vector<ai::schema::ToolDefinition> &tools);

// The `tools/call` handler: prefixes the requested short name, rejects tools
// we did not offer, and waits for the pending call's MCP result. Throws
// std::runtime_error for an unregistered tool.
asio::awaitable<schema::Json> call(const std::vector<ai::schema::ToolDefinition> &tools,
                                   pending::Pending &pendingCalls, const std::string &name);

}  // namespace lazycode::ai::claude_agent::tools::server
