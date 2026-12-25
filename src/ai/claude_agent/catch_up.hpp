#pragma once

#include <cstddef>
#include <vector>

#include "ai/claude_agent/prompt.hpp"
#include "schema/codec.hpp"

namespace lazycode::ai::claude_agent::catch_up {

std::vector<lazycode::schema::Json> content(const prompt::Prompt &value, std::size_t start = 0);

}  // namespace lazycode::ai::claude_agent::catch_up
