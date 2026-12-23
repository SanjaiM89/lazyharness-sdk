#pragma once

#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// job endpoints live in the experimental group (see experimental.ts).
std::vector<Route> jobEndpoints();

}  // namespace lazycode::protocol::groups
