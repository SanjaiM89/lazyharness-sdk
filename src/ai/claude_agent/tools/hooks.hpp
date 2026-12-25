#pragma once

#include <functional>
#include <vector>

#include "ai/claude_agent/tools/pending.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::tools::hooks {

using Callback = std::function<schema::Json(const schema::Json &)>;

struct Group {
  std::vector<Callback> hooks;
};

// The Claude Agent SDK Options["hooks"] registrations this bridge installs.
struct Options {
  std::vector<Group> PreToolUse;
  std::vector<Group> PostToolUse;
};

Options make(pending::Pending pending);

}  // namespace lazycode::ai::claude_agent::tools::hooks
