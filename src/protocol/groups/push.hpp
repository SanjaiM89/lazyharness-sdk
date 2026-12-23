#pragma once

#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// push endpoints live in the experimental group (see experimental.ts).
std::vector<Route> pushEndpoints();

}  // namespace lazycode::protocol::groups
