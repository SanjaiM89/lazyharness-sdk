#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "ai/claude_agent/prompt.hpp"
#include "ai/claude_agent/record.hpp"

namespace lazycode::ai::claude_agent::sync_decision {

struct Decision {
  // "fresh" | "changed" | "catch-up" | "continue"
  std::string kind;
  std::size_t start = 0;

  bool operator==(const Decision &) const = default;
};

struct Boundary {
  std::string messageID;
  std::size_t start = 0;
  std::vector<sync_record::Checkpoint> history;

  bool operator==(const Boundary &) const = default;
};

Decision decide(const prompt::Prompt &value,
                const sync_record::Record *record = nullptr);

// A branch must not end between a native tool call and its results.
std::optional<Boundary> boundary(const prompt::Prompt &value,
                                 const sync_record::Record *record = nullptr);

}  // namespace lazycode::ai::claude_agent::sync_decision
