#pragma once

#include <vector>

#include "ai/claude_agent/prompt.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::convert_to_claude_message {

// Claude can't be given earlier turns, so their roles become text tags.
// Attachments stay real content blocks.
std::vector<lazycode::schema::Json> content(const prompt::Prompt &value);

}  // namespace lazycode::ai::claude_agent::convert_to_claude_message
