#pragma once

#include <optional>
#include <string>
#include <vector>

namespace lazycode::ai::claude_agent::sync_record {

struct Checkpoint {
  std::string hash;
  std::optional<std::string> claudeMessageID;

  bool operator==(const Checkpoint &) const = default;
};

// One Claude Agent session's bridge state. History is absent when there is no
// saved run to reconcile; interrupted marks a cancelled reply owned by Claude.
struct Record {
  std::string claudeSessionID;
  std::vector<Checkpoint> history;
  bool interrupted = false;

  bool operator==(const Record &) const = default;
};

}  // namespace lazycode::ai::claude_agent::sync_record
