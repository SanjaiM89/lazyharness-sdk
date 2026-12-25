#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "ai/claude_agent/prompt.hpp"

namespace lazycode::ai::claude_agent::fingerprint {

struct Group {
  std::string hash;
  std::string role;
  std::size_t start = 0;
  std::size_t end = 0;

  bool operator==(const Group &) const = default;
};

struct CheckpointHash {
  std::string hash;

  bool operator==(const CheckpointHash &) const = default;
};

// OpenCode lowers tool attachments into this separate user message.
bool isToolMedia(const prompt::Message &message);

// Stable content groups for history reconciliation. System messages and
// invisible parts are skipped; consecutive user notes merge and sort unless a
// supplied checkpoint marks the end of a submitted input.
std::vector<Group> groups(const prompt::Prompt &value,
                          const std::vector<CheckpointHash> &prefix = {});

}  // namespace lazycode::ai::claude_agent::fingerprint
