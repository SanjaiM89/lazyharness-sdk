#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "ai/schema/messages.hpp"

namespace lazycode::ai::claude_agent::instructions {

// Claude Code writes its own date and environment, so OpenCode's would repeat them.
bool suppliedByClaude(std::string_view key);

// The first part is OpenCode's own prompt, which Claude Code's prompt replaces.
// A part carrying experimental instruction metadata is expanded to the
// instructions whose keys Claude does not supply; any other part contributes
// its text. Returned blocks are joined by a blank line.
std::string fromSystem(const std::vector<lazycode::ai::schema::SystemPart> &system);

}  // namespace lazycode::ai::claude_agent::instructions
