#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lazycode::ai::claude_agent::tools::names {

inline constexpr std::string_view PREFIX = "mcp__opencode__";

// A tool name safe to show Claude Code: unchanged when it already fits and
// uses only letters, digits, '_' or '-', otherwise sanitized and shortened
// with a SHA-256 suffix that keeps distinct tools distinct.
std::string shortName(std::string_view name);

// Undefined for a tool we did not offer. Claude Code answers those calls
// itself, without our hooks or server.
std::optional<std::string> original(std::string_view name, const std::vector<std::string> &toolNames);

}  // namespace lazycode::ai::claude_agent::tools::names
