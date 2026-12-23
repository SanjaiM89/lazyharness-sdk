#pragma once

#include <vector>

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// blob endpoints live in the experimental group (see experimental.ts).
std::vector<Route> blobEndpoints();

}  // namespace lazycode::protocol::groups
