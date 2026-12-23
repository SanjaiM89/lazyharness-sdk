#pragma once

#include <vector>

#include "ai/schema/messages.hpp"

namespace lazycode::ai::tool_history {

// Normalizes a conversation before it is sent: local tool calls that never got
// a result get an error result, empty results become "(no tool output)", a
// result takes its call's name, and system updates wait until every pending
// call is answered. Upstream returns the same array when nothing changed; a
// C++ value return makes that equality rather than identity.
std::vector<schema::Message> normalizeToolHistory(const std::vector<schema::Message> &messages);

}  // namespace lazycode::ai::tool_history
