#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/prompt.hpp"
#include "ai/claude_agent/record.hpp"

namespace lazycode::ai::claude_agent::checkpoints {

struct Input {
  const prompt::Prompt *prompt = nullptr;
  const sync_record::Record *previous = nullptr;
  std::optional<std::string> userID;
  // Reply parts are text or tool-call parts.
  std::vector<prompt::Part> reply;
  std::optional<std::string> messageID;
  std::map<std::string, std::string> toolMessages;
};

std::vector<sync_record::Checkpoint> build(const Input &input);

}  // namespace lazycode::ai::claude_agent::checkpoints
