#pragma once

#include <optional>
#include <string>

#include "ai/claude_agent/prompt.hpp"

namespace lazycode::ai::claude_agent::system_prompt {

inline constexpr const char *AGENT_OPTION = "claudeCodeAgent";
inline constexpr const char *INSTRUCTIONS_OPTION = "claudeCodeInstructions";

struct SystemPrompt {
  std::string type = "preset";
  std::string preset = "claude_code";
  bool snapshot = false;
  std::string append;

  bool operator==(const SystemPrompt &) const = default;
};

SystemPrompt make(const std::optional<std::string> &role = std::nullopt,
                  const std::optional<std::string> &instructions = std::nullopt);

std::string utility(const prompt::Prompt &value);

}  // namespace lazycode::ai::claude_agent::system_prompt
