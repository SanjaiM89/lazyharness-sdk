#pragma once

#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// automation endpoints live in the experimental group (see experimental.ts).
std::vector<Route> automationEndpoints();

}  // namespace lazycode::protocol::groups
