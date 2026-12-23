#pragma once

#include "protocol/api.hpp"

namespace lazycode::protocol::groups {

// server.experimental: routes under /api/experimental, without compatibility
// guarantees. The persistent PTY prototype's group is extended with every
// other experimental endpoint.
Group makeExperimentalGroup();

}  // namespace lazycode::protocol::groups
