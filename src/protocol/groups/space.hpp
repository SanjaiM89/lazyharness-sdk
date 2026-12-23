#pragma once

#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// space endpoints live in the experimental group (see experimental.ts).
std::vector<Route> spaceEndpoints();

}  // namespace lazycode::protocol::groups
