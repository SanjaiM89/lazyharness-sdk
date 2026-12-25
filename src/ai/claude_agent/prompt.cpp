#include "ai/claude_agent/prompt.hpp"

namespace lazycode::ai::claude_agent::prompt {

std::string_view roleName(Role role) {
  switch (role) {
    case Role::System:
      return "system";
    case Role::User:
      return "user";
    case Role::Assistant:
      return "assistant";
    case Role::Tool:
      return "tool";
  }
  return "";
}

Part textPart(std::string text) {
  Part part;
  part.type = Part::Type::Text;
  part.text = std::move(text);
  return part;
}

Part reasoningPart(std::string text) {
  Part part;
  part.type = Part::Type::Reasoning;
  part.text = std::move(text);
  return part;
}

Part filePart(std::string mediaType, FileData data, std::optional<std::string> filename) {
  Part part;
  part.type = Part::Type::File;
  part.mediaType = std::move(mediaType);
  part.data = std::move(data);
  part.filename = std::move(filename);
  return part;
}

Part toolCallPart(std::string toolCallId, std::string toolName, lazycode::schema::Json input) {
  Part part;
  part.type = Part::Type::ToolCall;
  part.toolCallId = std::move(toolCallId);
  part.toolName = std::move(toolName);
  part.input = std::move(input);
  return part;
}

Part toolResultPart(std::string toolCallId, std::string toolName, lazycode::schema::Json output) {
  Part part;
  part.type = Part::Type::ToolResult;
  part.toolCallId = std::move(toolCallId);
  part.toolName = std::move(toolName);
  part.output = std::move(output);
  return part;
}

Message system(std::string text) {
  Message message;
  message.role = Role::System;
  message.content.push_back(textPart(std::move(text)));
  return message;
}

Message user(std::string text) {
  Message message;
  message.role = Role::User;
  message.content.push_back(textPart(std::move(text)));
  return message;
}

Message assistant(std::string text) {
  Message message;
  message.role = Role::Assistant;
  message.content.push_back(textPart(std::move(text)));
  return message;
}

Message tool(std::vector<Part> content) {
  Message message;
  message.role = Role::Tool;
  message.content = std::move(content);
  return message;
}

}  // namespace lazycode::ai::claude_agent::prompt
