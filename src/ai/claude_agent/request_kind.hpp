#pragma once

namespace lazycode::ai::claude_agent::request_kind {

inline constexpr const char *HEADER = "x-opencode-claude-agent-kind";
inline constexpr const char *SESSION_HEADER = "x-opencode-session-id";
inline constexpr const char *FORK_HEADER = "x-opencode-claude-agent-fork-source";

}  // namespace lazycode::ai::claude_agent::request_kind
