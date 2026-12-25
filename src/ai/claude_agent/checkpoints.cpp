#include "ai/claude_agent/checkpoints.hpp"

#include "ai/claude_agent/fingerprint.hpp"

namespace lazycode::ai::claude_agent::checkpoints {

std::vector<sync_record::Checkpoint> build(const Input &input) {
  std::vector<sync_record::Checkpoint> history;
  const prompt::Prompt &value = input.prompt ? *input.prompt : prompt::Prompt{};
  const auto groups = fingerprint::groups(value);
  for (std::size_t i = 0; i < groups.size(); i++) {
    const auto &group = groups[i];
    std::optional<std::string> claudeMessageID;
    if (input.previous && i < input.previous->history.size() &&
        input.previous->history[i].hash == group.hash)
      claudeMessageID = input.previous->history[i].claudeMessageID;
    if (group.role == "tool") {
      for (std::size_t index = group.start; index < group.end && index < value.size(); index++) {
        const auto &message = value[index];
        if (message.role != prompt::Role::Tool) continue;
        for (const auto &part : message.content) {
          if (part.type != prompt::Part::Type::ToolResult) continue;
          const auto toolMessage = input.toolMessages.find(part.toolCallId);
          if (toolMessage != input.toolMessages.end()) claudeMessageID = toolMessage->second;
        }
      }
    }
    const bool isLast = i == groups.size() - 1;
    if (isLast && input.userID && !input.userID->empty()) claudeMessageID = *input.userID;
    history.push_back(sync_record::Checkpoint{group.hash, std::move(claudeMessageID)});
  }
  if (!input.reply.empty()) {
    const auto replyGroups = fingerprint::groups(prompt::Prompt{prompt::Message{prompt::Role::Assistant, input.reply}});
    if (!replyGroups.empty()) history.push_back(sync_record::Checkpoint{replyGroups[0].hash, input.messageID});
  }
  return history;
}

}  // namespace lazycode::ai::claude_agent::checkpoints
