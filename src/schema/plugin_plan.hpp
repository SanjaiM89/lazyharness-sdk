#pragma once

#include <string>
#include <string_view>

#include "schema/agent.hpp"
#include "schema/tool.hpp"

namespace lazycode::schema::plugin_plan {

// The directory Plan may write plan files into: <home>/.opencode/plan.
std::string planDirectory(std::string_view home);

// Enter/leave instructions for the Plan agent.
agent::Instructions instructions(std::string_view home);

// Applies the plugin's agent transform to the plan agent: name, description,
// primary mode, instructions and permissions (edit allowed only inside the
// Plan directory, everything else denied; question allowed).
void applyAgent(agent::Info &agent, std::string_view home);

// Applies the execute.after tool hook. Rewrites a Permission.BlockedError from
// edit/write/patch run by the plan agent into a tool failure naming the Plan
// directory. Returns true when the error was replaced.
bool rewriteBlockedError(std::string_view agentID, std::string_view status, std::string_view toolName,
                         tool::Error &error, std::string_view home);

}  // namespace lazycode::schema::plugin_plan
