#include "ai/claude_agent/system_prompt.hpp"

#include <vector>

namespace lazycode::ai::claude_agent::system_prompt {
namespace {

constexpr const char *PRIMARY_APPEND =
    "<runtime_info>You are running in OpenCode through the Claude Code harness. Mention this only when asked.</runtime_info>";

}  // namespace

SystemPrompt make(const std::optional<std::string> &role, const std::optional<std::string> &instructions) {
  std::vector<std::string> blocks{PRIMARY_APPEND};
  if (role && !role->empty()) blocks.push_back("# Agent role (from OpenCode)\n" + *role);
  if (instructions && !instructions->empty()) blocks.push_back(*instructions);
  SystemPrompt prompt;
  prompt.append = blocks[0];
  for (std::size_t i = 1; i < blocks.size(); i++) prompt.append += "\n\n" + blocks[i];
  return prompt;
}

std::string utility(const prompt::Prompt &value) {
  std::vector<std::string> blocks;
  for (const auto &message : value) {
    if (message.role != prompt::Role::System) continue;
    std::string content;
    for (const auto &part : message.content) {
      if (part.type == prompt::Part::Type::Text) content += part.text;
    }
    blocks.push_back(std::move(content));
  }
  std::string result;
  for (std::size_t i = 0; i < blocks.size(); i++) {
    if (i > 0) result += "\n\n";
    result += blocks[i];
  }
  return result;
}

}  // namespace lazycode::ai::claude_agent::system_prompt
