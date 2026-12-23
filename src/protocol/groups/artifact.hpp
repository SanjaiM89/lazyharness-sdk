#pragma once

#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// artifact endpoints live in the experimental group (see experimental.ts).
std::vector<Route> artifactEndpoints();

}  // namespace lazycode::protocol::groups
