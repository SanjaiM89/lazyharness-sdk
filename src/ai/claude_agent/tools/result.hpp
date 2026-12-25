#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/prompt.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::tools::result {

struct Result {
  // The MCP CallToolResult envelope Claude Code's tool bridge returns.
  lazycode::schema::Json mcp;
  // Content blocks the PostToolUse hook substitutes for tool_result.content
  // when an attachment cannot travel in an MCP envelope.
  std::optional<std::vector<lazycode::schema::Json>> replacement;

  bool operator==(const Result &) const = default;
};

// Converts a LanguageModelV3 tool-result output (and optional following file
// parts) into the MCP result plus the hook replacement.
Result convert(const lazycode::schema::Json &output,
               const std::vector<prompt::Part> &files = {},
               bool failed = false);

struct Collected {
  std::map<std::string, Result> results;
  std::size_t end = 0;
  bool aborted = false;

  bool operator==(const Collected &) const = default;
};

// Converts the leading run of tool groups starting at `start`, attaching the
// group's media to its last result. Stops before any non-tool group.
Collected collect(const prompt::Prompt &value, std::size_t start);

}  // namespace lazycode::ai::claude_agent::tools::result
